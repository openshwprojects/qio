/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// backEndMetalAPI.cpp - Metal renderer backend on unified backEndShared + mtlDevice_i RHI
#include "mtl_rhi.h"

#include "../backEndShared/rbUniformData.h"
#include "../backEndShared/rbSharedState.h"
#include "../backEndShared/rbStageEvaluator.h"
#include "../backEndShared/rbProceduralMesh.h"
#include "../backEndShared/rbImageUtils.h"

#include <api/iFaceMgrAPI.h>
#include <api/vfsAPI.h>
#include <api/cvarAPI.h>
#include <api/coreAPI.h>
#include <api/inputSystemAPI.h>
#include <api/sdlSharedAPI.h>
#include <api/rbAPI.h>
#include <api/rAPI.h>
#include <api/materialSystemAPI.h>
#include <api/imgAPI.h>
#include <api/textureAPI.h>
#include <api/cubeMapAPI.h>
#include <api/mtrAPI.h>
#include <api/mtrStageAPI.h>
#include <api/rLightAPI.h>
#include <api/occlusionQueryAPI.h>

#include <renderer/rVertexBuffer.h>
#include <renderer/rIndexBuffer.h>
#include <renderer/rPointBuffer.h>
#include <shared/r2dVert.h>
#include <shared/textureWrapMode.h>
#include <shared/startupProfile.h>

iFaceMgrAPI_i *g_iFaceMan = 0;
vfsAPI_s *g_vfs = 0;
cvarsAPI_s *g_cvars = 0;
coreAPI_s *g_core = 0;
inputSystemAPI_i *g_inputSystem = 0;
sdlSharedAPI_i *g_sharedSDLAPI = 0;
rbAPI_i *rb = 0;
materialSystemAPI_i *g_ms = 0;
rAPI_i *rf = 0;
imgAPI_i *g_img = 0;

struct mtlTargetSlot_s {
	mtlRenderTarget_i *rt;

	mtlTargetSlot_s() : rt(0) {}
	void destroy(mtlDevice_i *dev) {
		if (rt && dev) {
			dev->destroyRenderTarget(rt);
		}
		rt = 0;
	}
	bool ensureCreated(mtlDevice_i *dev, u32 w, u32 h, mtlPixelFormat_e fmt, bool withDS) {
		if (dev == 0 || w == 0 || h == 0) return true;
		if (rt && rt->getWidth() == w && rt->getHeight() == h &&
			rt->getColorFormat() == fmt && rt->hasDepthStencil() == withDS)
		{
			return false;
		}
		destroy(dev);
		rt = dev->createRenderTarget(w, h, fmt, withDS);
		return rt == 0;
	}
};

class rbMetal_c;

class mtlBackendOcclusionQuery_c : public occlusionQueryAPI_i {
	rbMetal_c *owner;
	mtlOcclusionQuery_i *rhiQuery;
	mutable u32 prevResult;
public:
	mtlBackendOcclusionQuery_c(rbMetal_c *inOwner, mtlOcclusionQuery_i *inQ)
		: owner(inOwner), rhiQuery(inQ), prevResult(0xffffffffu) {}
	virtual ~mtlBackendOcclusionQuery_c();
	virtual bool isResultAvailable() const;
	virtual u32 getNumSamplesPassed() const;
	virtual void assignSphereQuery(const vec3_c &center, float radius);
	virtual u32 getPreviousResult() const { return prevResult; }
	virtual u32 waitForLatestResult() const;
};

class rbMetal_c : public rbAPI_i {
	friend class mtlBackendOcclusionQuery_c;

	rbSharedState_c st;
	mtlDevice_i *dev;
	u32 winWidth, winHeight;
	bool backendInitialized;
	bool bDrawingShadowVolumes;
	bool stencilTestEnabled;
	mtlFillMode_e curFillMode;
	cullType_e curCullType;
	blendDef_s curBlend;
	bool curColorMask[4];

	mtlPixelFormat_e activeColorFmt;
	bool activeHasDS;

	mtlTexture_i *whiteTex;
	mtlTargetSlot_s sunShadowRT[3];
	mtlTargetSlot_s spotShadowRT;
	mtlTargetSlot_s pointShadowRT[6];
	mtlTargetSlot_s screenRT;
	mtlTargetSlot_s screenRT2;
	mtlTargetSlot_s quarterRT;

	rVertexBuffer_c stageVerts;
	rVertexBuffer_c deformVerts;
	rIndexBuffer_c deformIndices;
	rVertexBuffer_c procVerts;
	rIndexBuffer_c procIndices;
	arraySTD_c<rVert_c> procLines;

public:
	rbMetal_c() {
		dev = 0;
		winWidth = 640;
		winHeight = 480;
		backendInitialized = false;
		bDrawingShadowVolumes = false;
		stencilTestEnabled = false;
		curFillMode = MTL_FILL_SOLID;
		curCullType = CT_TWO_SIDED;
		curColorMask[0] = curColorMask[1] = curColorMask[2] = curColorMask[3] = true;
		activeColorFmt = MTL_FMT_RGBA8_UNORM;
		activeHasDS = true;
		whiteTex = 0;
	}

	virtual backEndType_e getType() const {
		return BET_METAL;
	}
	virtual const char *getBackendInfoStr() const {
		return dev ? dev->getInfoString() : "Metal (uninitialized)";
	}
	virtual u32 getWinWidth() const {
		return winWidth;
	}
	virtual u32 getWinHeight() const {
		return winHeight;
	}
	virtual bool gpuTexGensSupported() const {
		return rb_gpuTexGens.getInt() != 0;
	}
	virtual bool areTangentsNeededForMaterial(const mtrAPI_i *mat) const {
		return RB_AreTangentsNeededForMaterial(mat);
	}

	bool shouldUseScreenRT() const {
		return rb_forceBlur.getInt() != 0 || rb_forceBloom.getInt() != 0;
	}

	void switchPassTarget(mtlRenderTarget_i *rt, bool clearColor, const float clearRGBA[4],
		bool clearDepth, float depthVal, bool clearStencil, u8 stencilVal)
	{
		if (dev == 0) return;
		activeColorFmt = rt ? rt->getColorFormat() : dev->getSwapChainColorFormat();
		activeHasDS = rt ? rt->hasDepthStencil() : true;
		dev->beginRenderPass(rt, clearColor, clearRGBA, clearDepth, depthVal, clearStencil, stencilVal);
	}

	void bindActiveMainTargetLoad() {
		if (dev == 0) return;
		const float zero[4] = { 0.f, 0.f, 0.f, 0.f };
		if (shouldUseScreenRT() && !screenRT.ensureCreated(dev, winWidth, winHeight, MTL_FMT_RGBA8_UNORM, true)) {
			switchPassTarget(screenRT.rt, false, zero, false, 1.0f, false, 0);
		} else {
			switchPassTarget(0, false, zero, false, 1.0f, false, 0);
		}
	}

	mtlTexture_i *resolveTexture(textureAPI_i *tex, bool fallbackWhite) const {
		mtlTexture_i *h = tex ? (mtlTexture_i *)tex->getInternalHandleV() : 0;
		if (h) return h;
		return fallbackWhite ? whiteTex : 0;
	}

	bool bindStageAndShader(const rbEvaluatedStage_s &desc) {
		if (dev == 0) return true;
		if (desc.disableStencilTest && stencilTestEnabled) {
			stencilTestEnabled = false;
		}

		curBlend = desc.blend;
		for (u32 i = 0; i < 4; i++) curColorMask[i] = desc.colorMask[i];
		curCullType = desc.cullType;

		mtlPipelineKey_s pKey;
		pKey.perm = desc.perm;
		pKey.vertexLayout = (desc.perm.shaderType == RB_SHADER_2D) ? MTL_VL_2D : MTL_VL_3D;
		pKey.colorFormat = activeColorFmt;
		pKey.hasDepthStencil = activeHasDS;
		pKey.blend = desc.blend;
		for (u32 i = 0; i < 4; i++) pKey.colorMask[i] = desc.colorMask[i];
		if (dev->setRenderPipeline(pKey)) {
			return true;
		}

		dev->setViewport(st.viewPortWidth, st.viewPortHeight, desc.minDepth, desc.maxDepth);

		mtlRasterKey_s rKey;
		rKey.fillMode = curFillMode;
		rKey.cullType = desc.cullType;
		rKey.depthBiasSlope = desc.polygonOffsetFactor;
		rKey.depthBiasUnits = desc.polygonOffsetUnits;
		dev->setRasterState(rKey);

		mtlDepthStencilKey_s dsKey;
		dsKey.depthEnable = !st.is2D;
		dsKey.depthWrite = !st.is2D && desc.depthWrite;
		dsKey.depthFunc = MTL_CMP_LESS_EQUAL;
		dsKey.stencilEnable = stencilTestEnabled;
		dsKey.stencilFunc = MTL_CMP_EQUAL;
		dsKey.stencilZFailOp = MTL_STENCIL_KEEP;
		dev->setDepthStencilState(dsKey);

		mtlTexture_i *texSlots[RB_NUM_TEXSLOTS];
		memset(texSlots, 0, sizeof(texSlots));
		texSlots[RB_TEXSLOT_COLORMAP]    = resolveTexture(desc.textures[RB_TEXSLOT_COLORMAP], true);
		texSlots[RB_TEXSLOT_LIGHTMAP]    = resolveTexture(desc.textures[RB_TEXSLOT_LIGHTMAP], false);
		texSlots[RB_TEXSLOT_BUMPMAP]     = resolveTexture(desc.textures[RB_TEXSLOT_BUMPMAP], false);
		texSlots[RB_TEXSLOT_HEIGHTMAP]   = resolveTexture(desc.textures[RB_TEXSLOT_HEIGHTMAP], false);
		texSlots[RB_TEXSLOT_DELUXEMAP]   = resolveTexture(desc.textures[RB_TEXSLOT_DELUXEMAP], false);
		texSlots[RB_TEXSLOT_SPECULARMAP] = resolveTexture(desc.textures[RB_TEXSLOT_SPECULARMAP], false);
		texSlots[RB_TEXSLOT_CUBEMAP]     = desc.cubeMap ? (mtlTexture_i *)desc.cubeMap->getInternalHandleV() : 0;

		if (!st.bDrawingSunShadowMapPass && st.curCubeMapSide < 0 && st.r_shadows == 2) {
			if (st.curLight) {
				if (st.curLight->isSpotLight()) {
					texSlots[RB_TEXSLOT_SHADOW0] = spotShadowRT.rt ? spotShadowRT.rt->getColorTexture() : whiteTex;
				} else {
					for (u32 s = 0; s < 6; s++) {
						texSlots[RB_TEXSLOT_SHADOW0 + s] = pointShadowRT[s].rt ? pointShadowRT[s].rt->getColorTexture() : whiteTex;
					}
				}
			} else if (st.bHasSunLight) {
				for (u32 l = 0; l < 3; l++) {
					texSlots[RB_TEXSLOT_SHADOW0 + l] = sunShadowRT[l].rt ? sunShadowRT[l].rt->getColorTexture() : whiteTex;
				}
			}
		}
		dev->setFragmentTextures(texSlots);

		textureAPI_i *t0 = desc.textures[RB_TEXSLOT_COLORMAP];
		textureAPI_i *t1 = desc.textures[RB_TEXSLOT_LIGHTMAP];
		const bool clamp0 = t0 && (t0->getWrapMode() == TWM_CLAMP || t0->getWrapMode() == TWM_CLAMP_TO_EDGE);
		const bool clamp1 = t1 && (t1->getWrapMode() == TWM_CLAMP || t1->getWrapMode() == TWM_CLAMP_TO_EDGE);
		dev->setFragmentSamplers(
			clamp0 ? MTL_SAMP_LINEAR_CLAMP : MTL_SAMP_LINEAR_WRAP,
			clamp1 ? MTL_SAMP_LINEAR_CLAMP : MTL_SAMP_LINEAR_WRAP,
			MTL_SAMP_LINEAR_CLAMP);

		dev->setUniforms(desc.uniforms, desc.perm);
		return false;
	}

	void drawIndexed3DBuffers(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (dev == 0 || rb_ignoreDrawCalls3D.getInt() || verts.size() == 0 || indices.getNumIndices() == 0) {
			return;
		}
		const mtlBuffer_i *vb = (const mtlBuffer_i *)verts.getInternalHandleVoid();
		const mtlBuffer_i *ib = (const mtlBuffer_i *)indices.getInternalHandleVoid();
		const bool usedGPU = (vb != 0 && ib != 0);

		dev->drawIndexed(
			MTL_PRIM_TRIANGLES,
			vb, verts.getArray(), verts.getSizeInBytes(), sizeof(rVert_c),
			ib, indices.getArray(), indices.getSizeInBytes(), indices.is32Bit(), indices.getNumIndices());

		if (usedGPU) {
			st.counters.c_gpuIndexBuffers++;
			st.counters.c_totalVertsVBO += verts.size();
			st.counters.c_totalTrisVBO += indices.getNumTriangles();
		} else {
			st.counters.c_cpuIndexBuffers++;
		}
		st.counters.c_totalVerts += verts.size();
		st.counters.c_totalTris += indices.getNumTriangles();
	}

	void drawLineVertices(const rVert_c *lineVerts, u32 numVerts, const float *rgba) {
		if (dev == 0 || lineVerts == 0 || numVerts < 2) return;
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (rgba) {
			desc.uniforms.materialColor[0] = rgba[0];
			desc.uniforms.materialColor[1] = rgba[1];
			desc.uniforms.materialColor[2] = rgba[2];
			desc.uniforms.materialColor[3] = 1.f;
		}
		if (bindStageAndShader(desc)) return;
		dev->drawPrimitives(MTL_PRIM_LINES, lineVerts, numVerts * sizeof(rVert_c), sizeof(rVert_c), numVerts);
	}

	void stopDrawingShadowVolumes() {
		if (!bDrawingShadowVolumes) return;
		curFillMode = MTL_FILL_SOLID;
		bDrawingShadowVolumes = false;
	}

	float getActiveShadowMapSize() const {
		if (st.curLight) {
			if (st.curLight->isSpotLight() && spotShadowRT.rt) return (float)spotShadowRT.rt->getWidth();
			if (!st.curLight->isSpotLight() && pointShadowRT[0].rt) return (float)pointShadowRT[0].rt->getWidth();
			return (float)st.curShadowMapW;
		}
		if (st.bHasSunLight && sunShadowRT[0].rt) return (float)sunShadowRT[0].rt->getWidth();
		return 1024.f;
	}

	// ---- rbAPI_i implementation ----
	virtual void setMaterial(mtrAPI_i *mat, textureAPI_i *lightmap, textureAPI_i *deluxemap) {
		st.setMaterial(mat, lightmap, deluxemap, rb_ignoreLightmaps.getInt() != 0);
	}
	virtual void unbindMaterial() {
		st.unbindMaterialState();
		curBlend = blendDef_s();
	}
	virtual void setColor4(const float *rgba) {
		st.setColor4(rgba);
	}
	virtual void setBindVertexColors(bool bBindVertexColors) {
		st.bHasVertexColors = bBindVertexColors;
		st.bindVertexColors = bBindVertexColors;
	}
	virtual void setCurrentDrawCallSort(drawCallSort_e sort) {
		st.curDrawCallSort = sort;
	}
	virtual void setRShadows(int newRShadows) {
		st.r_shadows = newRShadows;
	}
	virtual void setSunShadowBounds(const aabb bounds[]) {
		memcpy(st.sunShadowBounds, bounds, sizeof(st.sunShadowBounds));
	}
	virtual void setCurLightShadowMapSize(int newW, int newH) {
		st.curShadowMapW = (u32)(newW > 0 ? newW : 512);
		st.curShadowMapH = (u32)(newH > 0 ? newH : 512);
	}
	virtual void setSunParms(bool bHasSunLight, const vec3_c &sunColor, const vec3_c &sunDirection, const aabb &newSunBounds) {
		st.bHasSunLight = bHasSunLight;
		st.sunColor = sunColor;
		st.sunDirection = sunDirection;
		st.sunLightBounds = newSunBounds;
	}
	virtual void setForcedMaterialMapFrame(int animMapFrame) {
		st.forcedMaterialFrameNum = animMapFrame;
	}
	virtual void setRenderTimeSeconds(float newCurTime) {
		st.timeNowSeconds = newCurTime;
	}
	virtual void setIsMirror(bool newBIsMirror) {
		st.setIsMirror(newBIsMirror);
	}
	virtual void setPortalDepth(u32 portalDepth) {
		st.portalDepth = portalDepth;
	}
	virtual void setPortalClipPlane(const plane_c &pl, bool bEnabled) {
		st.setPortalClipPlane(pl, bEnabled);
	}
	virtual void beginDrawingSky() {
		st.bDrawingSky = true;
	}
	virtual void endDrawingSky() {
		st.bDrawingSky = false;
	}
	virtual void setBlendMap(textureAPI_i *t) {
		st.lastBlendMap = t;
	}
	virtual void setBlendMapBounds(const aabb &bb) {
		st.blendMapBounds = bb;
	}
	virtual void setBDrawEditorImageStages(bool newBDraw) {
		st.bDrawEditorImageStages = newBDraw;
	}
	virtual void setBSkipStaticEnvCubeMapStages(bool newBSkip) {
		st.bSkipStaticEnvCubeMapStages = newBSkip;
	}
	virtual void setBDrawOnlyOnDepthBuffer(bool bNew) {
		st.bDrawOnlyOnDepthBuffer = bNew;
	}
	virtual void setAdditiveBlending() {
		curBlend.src = BM_ONE;
		curBlend.dst = BM_ONE;
	}
	virtual void setViewPort(u32 newWidth, u32 newHeight) {
		st.setViewPortSize(newWidth, newHeight);
		if (dev) {
			dev->setViewport(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
		}
	}

	virtual void setCurLight(const rLightAPI_i *light) {
		if (st.curLight == light) return;
		st.curLight = light;
		if (dev) {
			dev->clearActiveDepthStencil(false, true, 1.0f, 0);
		}
	}

	virtual void setBDrawingSunShadowMapPass(bool bNewDrawingSunShadowMapPass, int newSunShadowMapLOD) {
		if (dev == 0) return;
		if (st.bDrawingSunShadowMapPass == bNewDrawingSunShadowMapPass && st.shadowMapLOD == newSunShadowMapLOD) {
			return;
		}
		if (bNewDrawingSunShadowMapPass) {
			u32 smSize = 1024;
			if (rb_forceSunShadowMapSize.getInt() > 0) {
				smSize = (u32)rb_forceSunShadowMapSize.getInt();
			}
			int lod = (newSunShadowMapLOD < 0) ? 0 : ((newSunShadowMapLOD > 2) ? 2 : newSunShadowMapLOD);
			if (!sunShadowRT[lod].ensureCreated(dev, smSize, smSize, MTL_FMT_R32_FLOAT, true)) {
				const float clearWhite[4] = { 1.f, 1.f, 1.f, 1.f };
				switchPassTarget(sunShadowRT[lod].rt, true, clearWhite, true, 1.0f, false, 0);
				dev->setViewport(smSize, smSize, 0.f, 1.f);
			}
			st.beginSunShadowPass(lod, smSize);
		} else {
			bindActiveMainTargetLoad();
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			dev->setViewport(winWidth, winHeight, 0.f, 1.f);
		}
	}

	virtual void setCurrentDrawCallCubeMapSide(int iCubeSide) {
		if (dev == 0 || iCubeSide == st.curCubeMapSide) return;
		if (iCubeSide == -1) {
			bindActiveMainTargetLoad();
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			dev->setViewport(winWidth, winHeight, 0.f, 1.f);
			return;
		}
		mtlTargetSlot_s *slot = (st.curLight && st.curLight->isSpotLight()) ? &spotShadowRT : &pointShadowRT[iCubeSide];
		if (!slot->ensureCreated(dev, st.curShadowMapW, st.curShadowMapH, MTL_FMT_R32_FLOAT, true)) {
			const float clearWhite[4] = { 1.f, 1.f, 1.f, 1.f };
			switchPassTarget(slot->rt, true, clearWhite, true, 1.0f, false, 0);
			dev->setViewport(st.curShadowMapW, st.curShadowMapH, 0.f, 1.f);
		}
		st.beginPointOrSpotShadowPass(iCubeSide);
	}

	virtual void beginFrame() {
		if (dev == 0) return;
		const float clearBlack[4] = { 0.f, 0.f, 0.f, 0.f };
		mtlRenderTarget_i *initialTarget = 0;
		if (shouldUseScreenRT() && !screenRT.ensureCreated(dev, winWidth, winHeight, MTL_FMT_RGBA8_UNORM, true)) {
			initialTarget = screenRT.rt;
		}
		activeColorFmt = initialTarget ? initialTarget->getColorFormat() : dev->getSwapChainColorFormat();
		activeHasDS = true;
		dev->beginFrame(initialTarget, clearBlack);
		dev->setViewport(winWidth, winHeight, 0.f, 1.f);
		st.beginFrame(g_ms);
	}

	virtual void endFrame() {
		if (dev == 0) return;
		stopDrawingShadowVolumes();
		dev->endFrameAndPresent();
		g_sharedSDLAPI->endFrame();

		if (rb_printFrameTriCounts.getInt() && g_core) {
			g_core->Print("%i input tris / %i total tris (%i in IBOs)\n", st.counters.c_inputTris, st.counters.c_totalTris, st.counters.c_totalTrisVBO);
		}
		if (rb_printFrameVertCounts.getInt() && g_core) {
			g_core->Print("%i input verts / %i total verts (%i in VBOs)\n", st.counters.c_inputVerts, st.counters.c_totalVerts, st.counters.c_totalVertsVBO);
		}
		st.endFrameReset();
	}

	virtual void clearDepthBuffer() {
		if (dev) {
			dev->clearActiveDepthStencil(true, false, 1.0f, 0);
		}
	}

	void drawPostProcessQuad(mtlTexture_i *src0, mtlTexture_i *src1, s32 postMode, u32 targetW, u32 targetH) {
		if (dev == 0) return;
		mtlPipelineKey_s pKey;
		pKey.perm.shaderType = RB_SHADER_2D;
		pKey.perm.postProcessMode = postMode;
		pKey.vertexLayout = MTL_VL_2D;
		pKey.colorFormat = activeColorFmt;
		pKey.hasDepthStencil = activeHasDS;
		if (dev->setRenderPipeline(pKey)) return;

		dev->setViewport(targetW, targetH, 0.f, 1.f);

		mtlRasterKey_s rKey;
		rKey.fillMode = MTL_FILL_SOLID;
		rKey.cullType = CT_TWO_SIDED;
		dev->setRasterState(rKey);

		mtlDepthStencilKey_s dsKey;
		dsKey.depthEnable = false;
		dsKey.depthWrite = false;
		dsKey.depthFunc = MTL_CMP_ALWAYS;
		dsKey.stencilEnable = false;
		dev->setDepthStencilState(dsKey);

		mtlTexture_i *texSlots[RB_NUM_TEXSLOTS];
		memset(texSlots, 0, sizeof(texSlots));
		texSlots[0] = src0;
		texSlots[1] = src1;
		dev->setFragmentTextures(texSlots);
		dev->setFragmentSamplers(MTL_SAMP_LINEAR_CLAMP, MTL_SAMP_LINEAR_CLAMP, MTL_SAMP_LINEAR_CLAMP);

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		dev->setUniforms(u, pKey.perm);

		r2dVert_s quad[4];
		u16 idx[6];
		RB_BuildFullScreenQuad2D((float)winWidth, (float)winHeight, false, quad, idx);
		dev->drawIndexed(MTL_PRIM_TRIANGLES, 0, quad, sizeof(quad), sizeof(r2dVert_s), 0, idx, sizeof(idx), false, 6);
	}

	virtual void setup2DView() {
		if (dev == 0) return;
		stopDrawingShadowVolumes();
		stencilTestEnabled = false;
		st.setup2DView(winWidth, winHeight);

		if (shouldUseScreenRT() && screenRT.rt) {
			const float zero[4] = { 0.f, 0.f, 0.f, 0.f };
			screenRT2.ensureCreated(dev, winWidth, winHeight, MTL_FMT_RGBA8_UNORM, false);
			if (rb_forceBloom.getInt() == 0) {
				switchPassTarget(screenRT2.rt, false, zero, false, 1.0f, false, 0);
				drawPostProcessQuad(screenRT.rt->getColorTexture(), 0, RBPOST_BLUR_H, winWidth, winHeight);

				switchPassTarget(0, false, zero, false, 1.0f, false, 0);
				drawPostProcessQuad(screenRT2.rt->getColorTexture(), 0, RBPOST_BLUR_V, winWidth, winHeight);
			} else {
				const u32 qw = (winWidth > 4) ? (winWidth / 4) : 1;
				const u32 qh = (winHeight > 4) ? (winHeight / 4) : 1;
				quarterRT.ensureCreated(dev, qw, qh, MTL_FMT_RGBA8_UNORM, false);

				switchPassTarget(quarterRT.rt, false, zero, false, 1.0f, false, 0);
				drawPostProcessQuad(screenRT.rt->getColorTexture(), 0, RBPOST_NONE, qw, qh);

				switchPassTarget(screenRT2.rt, false, zero, false, 1.0f, false, 0);
				drawPostProcessQuad(screenRT.rt->getColorTexture(), quarterRT.rt->getColorTexture(), RBPOST_BLOOM, winWidth, winHeight);

				switchPassTarget(screenRT.rt, false, zero, false, 1.0f, false, 0);
				drawPostProcessQuad(screenRT2.rt->getColorTexture(), 0, RBPOST_BLUR_H, winWidth, winHeight);

				switchPassTarget(0, false, zero, false, 1.0f, false, 0);
				drawPostProcessQuad(screenRT.rt->getColorTexture(), 0, RBPOST_BLUR_V, winWidth, winHeight);
			}
		}

		dev->setViewport(winWidth, winHeight, 0.f, 1.f);
	}

	virtual void setup3DView(const vec3_c &newCamPos, const axis_c &camAxis) {
		st.setup3DView(newCamPos, camAxis);
	}
	virtual void setupProjection3D(const projDef_s *pd) {
		st.setupProjection3D(pd);
	}
	virtual void setupWorldSpace() {
		st.setupWorldSpace();
	}
	virtual void setupEntitySpace(const axis_c &axis, const vec3_c &origin) {
		st.setupEntitySpace(axis, origin);
	}
	virtual void setupEntitySpace2(const vec3_c &angles, const vec3_c &origin) {
		st.setupEntitySpace2(angles, origin);
	}

	virtual void draw2D(const r2dVert_s *verts, u32 numVerts, const u16 *indices, u32 numIndices) {
		if (dev == 0 || verts == 0 || indices == 0 || numVerts == 0 || numIndices < 3) return;
		stopDrawingShadowVolumes();

		u32 numStages = (st.lastMat && st.lastMat->getNumStages() > 0) ? st.lastMat->getNumStages() : 1;
		for (u32 i = 0; i < numStages; i++) {
			rbEvaluatedStage_s desc;
			RB_Evaluate2DStage(st, i, desc);
			if (desc.skipStage) continue;
			if (bindStageAndShader(desc)) continue;
			dev->drawIndexed(
				MTL_PRIM_TRIANGLES,
				0, verts, numVerts * sizeof(r2dVert_s), sizeof(r2dVert_s),
				0, indices, numIndices * sizeof(u16), false, numIndices);
		}
	}

	void drawWireframeOverlay(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, bool noDepth) {
		bool savedStencil = stencilTestEnabled;
		stencilTestEnabled = false;

		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		desc.uniforms.materialColor[0] = 1.f;
		desc.uniforms.materialColor[1] = 1.f;
		desc.uniforms.materialColor[2] = 1.f;
		desc.uniforms.materialColor[3] = 1.f;
		if (noDepth) {
			desc.minDepth = 0.f;
			desc.maxDepth = 0.f;
		}
		curFillMode = MTL_FILL_WIREFRAME;
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(verts, indices);
		}
		curFillMode = MTL_FILL_SOLID;
		dev->setViewport(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
		stencilTestEnabled = savedStencil;
	}

	virtual void drawElements(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (dev == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;

		const rVertexBuffer_c *useVerts = &verts;
		const rIndexBuffer_c *useIndices = &indices;
		if (RB_ApplyMaterialDeforms(st, verts, indices, deformVerts, deformIndices)) {
			useVerts = &deformVerts;
			useIndices = &deformIndices;
		}

		st.counters.c_materialDrawCalls++;
		st.counters.c_inputVerts += useVerts->size();
		st.counters.c_inputTris += useIndices->getNumTriangles();

		stopDrawingShadowVolumes();

		if (st.bDrawOnlyOnDepthBuffer) {
			rbEvaluatedStage_s depthDesc;
			RB_EvaluateDepthPassDraw(st, *useVerts, depthDesc);
			if (depthDesc.skipStage) return;
			if (st.bDrawingSunShadowMapPass || st.curCubeMapSide >= 0) {
				depthDesc.colorMask[0] = depthDesc.colorMask[1] = depthDesc.colorMask[2] = depthDesc.colorMask[3] = true;
				depthDesc.uniforms.materialColor[3] = 1.f;
			}
			if (!bindStageAndShader(depthDesc)) {
				drawIndexed3DBuffers(*useVerts, *useIndices);
			}
			return;
		}

		bool bForceWireframe = false;
		const u32 numStages = (st.lastMat && st.lastMat->getNumStages() > 0) ? st.lastMat->getNumStages() : 1;
		const float activeSMSize = getActiveShadowMapSize();

		for (u32 i = 0; i < numStages; i++) {
			rbEvaluatedStage_s desc;
			RB_Evaluate3DStage(st, rf, i, gpuTexGensSupported(), activeSMSize, *useVerts, *useIndices, stageVerts, desc);
			if (desc.forceWireframeOverlay) bForceWireframe = true;
			if (desc.skipStage) continue;
			if (bindStageAndShader(desc)) continue;
			drawIndexed3DBuffers(*desc.selectedVerts, *useIndices);
			if (rb_showNormalColors.getInt()) break;
		}

		if (bForceWireframe) {
			drawWireframeOverlay(*useVerts, *useIndices, true);
		} else if (rb_showTris.getInt()) {
			drawWireframeOverlay(*useVerts, *useIndices, rb_showTris.getInt() == 1);
		}
		if (rb_showNormals.getInt()) {
			RB_BuildNormalDebugLines(*useVerts, 10.f, procLines);
			float white[3] = { 1.f, 1.f, 1.f };
			drawLineVertices(procLines.getArray(), procLines.size(), white);
		}
	}

	virtual void drawElements_wireframe(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (dev == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		drawWireframeOverlay(verts, indices, false);
	}

	virtual void drawElementsWithSingleTexture(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, textureAPI_i *tex) {
		if (dev == 0 || tex == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		stopDrawingShadowVolumes();
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, tex, RB_SHADER_GENERIC, desc);
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(verts, indices);
		}
	}

	virtual void drawIndexedShadowVolume(const rPointBuffer_c *points, const rIndexBuffer_c *indices) {
		if (dev == 0 || points == 0 || indices == 0 || points->size() == 0 || indices->getNumIndices() == 0) return;

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		u.materialColor[0] = 1.f;
		u.materialColor[1] = 1.f;
		u.materialColor[2] = 0.f;
		u.materialColor[3] = 0.5f;

		mtlPipelineKey_s pKey;
		pKey.perm.shaderType = RB_SHADER_DEPTH_PASS;
		pKey.vertexLayout = MTL_VL_SHADOW;
		pKey.colorFormat = activeColorFmt;
		pKey.hasDepthStencil = activeHasDS;

		if (rb_showShadowVolumes.getInt()) {
			pKey.blend.src = BM_ONE;
			pKey.blend.dst = BM_ONE;
			pKey.colorMask[0] = pKey.colorMask[1] = pKey.colorMask[2] = pKey.colorMask[3] = true;
			if (dev->setRenderPipeline(pKey)) return;

			mtlDepthStencilKey_s dsKey;
			dsKey.depthEnable = true;
			dsKey.depthWrite = false;
			dsKey.depthFunc = MTL_CMP_LESS_EQUAL;
			dsKey.stencilEnable = false;
			dev->setDepthStencilState(dsKey);

			mtlRasterKey_s rKey;
			rKey.fillMode = (rb_showShadowVolumes.getInt() == 2) ? MTL_FILL_WIREFRAME : MTL_FILL_SOLID;
			rKey.cullType = st.resolveCullType(CT_FRONT_SIDED, false);
			dev->setRasterState(rKey);

			dev->setUniforms(u, pKey.perm);
			dev->drawIndexed(
				MTL_PRIM_TRIANGLES,
				0, points->getArray(), points->getSizeInBytes(), sizeof(hashVec3_c),
				0, indices->getArray(), indices->getSizeInBytes(), indices->is32Bit(), indices->getNumIndices());
			return;
		}

		pKey.colorMask[0] = pKey.colorMask[1] = pKey.colorMask[2] = pKey.colorMask[3] = false;
		if (dev->setRenderPipeline(pKey)) return;
		dev->setUniforms(u, pKey.perm);

		stencilTestEnabled = true;
		bDrawingShadowVolumes = true;

		mtlRasterKey_s rKey;
		rKey.fillMode = MTL_FILL_SOLID;
		rKey.cullType = st.resolveCullType(CT_BACK_SIDED, false);
		dev->setRasterState(rKey);

		mtlDepthStencilKey_s dsKey;
		dsKey.depthEnable = true;
		dsKey.depthWrite = false;
		dsKey.depthFunc = MTL_CMP_LESS;
		dsKey.stencilEnable = true;
		dsKey.stencilFunc = MTL_CMP_ALWAYS;
		dsKey.stencilZFailOp = MTL_STENCIL_INCR;
		dev->setDepthStencilState(dsKey);

		dev->drawIndexed(
			MTL_PRIM_TRIANGLES,
			0, points->getArray(), points->getSizeInBytes(), sizeof(hashVec3_c),
			0, indices->getArray(), indices->getSizeInBytes(), indices->is32Bit(), indices->getNumIndices());

		rKey.cullType = st.resolveCullType(CT_FRONT_SIDED, false);
		dev->setRasterState(rKey);
		dsKey.stencilZFailOp = MTL_STENCIL_DECR;
		dev->setDepthStencilState(dsKey);

		dev->drawIndexed(
			MTL_PRIM_TRIANGLES,
			0, points->getArray(), points->getSizeInBytes(), sizeof(hashVec3_c),
			0, indices->getArray(), indices->getSizeInBytes(), indices->is32Bit(), indices->getNumIndices());
	}

	virtual void drawCapsuleZ(const float *xyz, float h, float w) {
		RB_BuildCapsuleZMesh(xyz, h, w, procVerts, procIndices);
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(procVerts, procIndices);
		}
	}
	virtual void drawBoxHalfSizes(const float *halfSizes) {
		RB_BuildBoxMesh(halfSizes, procVerts, procIndices);
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(procVerts, procIndices);
		}
	}
	virtual void drawLineFromTo(const float *from, const float *to, const float *colorRGB, float lineWidth) {
		(void)lineWidth;
		procLines.resize(2);
		procLines[0].xyz.set(from[0], from[1], from[2]);
		procLines[0].setRGBA(255, 255, 255, 255);
		procLines[1].xyz.set(to[0], to[1], to[2]);
		procLines[1].setRGBA(255, 255, 255, 255);
		drawLineVertices(procLines.getArray(), 2, colorRGB);
	}
	virtual void drawBBLines(const aabb &bb) {
		RB_BuildAABBLines(bb, procLines);
		drawLineVertices(procLines.getArray(), procLines.size(), 0);
	}
	virtual void drawWinding(const vec3_c *p, u32 numPoints, u32 stride) {
		RB_BuildWindingMesh(p, 0, numPoints, stride, 0, procVerts, procIndices);
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(procVerts, procIndices);
		}
	}
	virtual void drawWindingTextured(const vec3_c *p, const vec2_c *tc, u32 numPoints, u32 stride) {
		RB_BuildWindingMesh(p, tc, numPoints, stride, sizeof(vec2_c), procVerts, procIndices);
		drawElements(procVerts, procIndices);
	}

	virtual occlusionQueryAPI_i *allocOcclusionQuery() {
		if (dev == 0) return 0;
		mtlOcclusionQuery_i *rq = dev->createOcclusionQuery();
		if (rq == 0) return 0;
		return new mtlBackendOcclusionQuery_c(this, rq);
	}

	virtual byte *getScreenShotRGB(u32 *w, u32 *h) const {
		if (dev == 0) return 0;
		return dev->readBackBufferRGB(st.viewPortWidth, st.viewPortHeight, w, h);
	}
	virtual void freeScreenShotData(byte *b) {
		delete[] b;
	}

	virtual void uploadTextureRGBA(textureAPI_i *out, const byte *data, u32 w, u32 h) {
		if (out == 0) return;
		out->setWidth(w);
		out->setHeight(h);
		if (dev == 0 || data == 0 || w == 0 || h == 0) {
			out->setInternalHandleV(0);
			return;
		}
		if (out->getInternalHandleV()) {
			freeTextureData(out);
		}
		mtlTexture_i *tex = dev->createTexture2DRGBA(data, w, h);
		if (tex == 0 && g_core) {
			g_core->RedWarning("rbMetal_c::uploadTextureRGBA: createTexture2DRGBA(%ux%u) failed\n", w, h);
		}
		out->setInternalHandleV(tex);
	}

	virtual void uploadLightmap(textureAPI_i *out, const byte *data, u32 w, u32 h, bool rgba) {
		if (rgba) {
			uploadTextureRGBA(out, data, w, h);
			return;
		}
		arraySTD_c<byte> tmpRGBA;
		tmpRGBA.resize(w * h * 4);
		RB_ConvertRGBToRGBA(data, tmpRGBA.getArray(), w * h);
		uploadTextureRGBA(out, tmpRGBA.getArray(), w, h);
	}

	virtual void freeTextureData(textureAPI_i *tex) {
		if (tex == 0) return;
		mtlTexture_i *obj = (mtlTexture_i *)tex->getInternalHandleV();
		if (obj && dev) {
			dev->destroyTexture(obj);
		}
		tex->setInternalHandleV(0);
	}

	virtual bool readTextureDataRGBA(textureAPI_i *tex, byte *out) {
		if (dev == 0 || tex == 0 || out == 0) return true;
		mtlTexture_i *obj = (mtlTexture_i *)tex->getInternalHandleV();
		if (obj == 0) return true;
		return dev->readTexture2DRGBA(obj, out);
	}

	virtual bool setTextureDataRGBA(textureAPI_i *tex, byte *in) {
		if (tex == 0 || in == 0) return true;
		uploadTextureRGBA(tex, in, tex->getWidth(), tex->getHeight());
		return tex->getInternalHandleV() == 0;
	}

	virtual bool uploadCubeMap(cubeMapAPI_i *out, const imageData_s *in) {
		if (dev == 0 || out == 0 || in == 0) return true;
		if (out->getInternalHandleV()) {
			freeCubeMap(out);
		}
		mtlTexture_i *cube = dev->createCubeMapRGBA(in);
		if (cube == 0) {
			if (g_core) g_core->RedWarning("rbMetal_c::uploadCubeMap: createCubeMapRGBA failed\n");
			return true;
		}
		out->setInternalHandleV(cube);
		return false;
	}

	virtual void freeCubeMap(cubeMapAPI_i *cm) {
		if (cm == 0) return;
		mtlTexture_i *cube = (mtlTexture_i *)cm->getInternalHandleV();
		if (cube && dev) {
			dev->destroyTexture(cube);
		}
		cm->setInternalHandleV(0);
	}

	virtual bool createVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || dev == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyVBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;
		mtlBuffer_i *b = dev->createStaticBuffer(ptr->getArray(), bytes, false);
		if (b == 0) return true;
		ptr->setInternalHandleVoid(b);
		return false;
	}

	virtual bool destroyVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		mtlBuffer_i *b = (mtlBuffer_i *)ptr->getInternalHandleVoid();
		if (dev) dev->destroyBuffer(b);
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual bool createIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || dev == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyIBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;
		mtlBuffer_i *b = dev->createStaticBuffer(ptr->getArray(), bytes, true);
		if (b == 0) return true;
		ptr->setInternalHandleVoid(b);
		return false;
	}

	virtual bool destroyIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		mtlBuffer_i *b = (mtlBuffer_i *)ptr->getInternalHandleVoid();
		if (dev) dev->destroyBuffer(b);
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual void init(bool bCreateWindow) {
		QIO_PROFILE_SCOPE("Metal.Init", g_core->Milliseconds);
		if (backendInitialized) return;
		AUTOCVAR_RegisterAutoCvars();

		if (bCreateWindow) {
			g_sharedSDLAPI->init();
		}
		winWidth = g_sharedSDLAPI->getWinWidth();
		winHeight = g_sharedSDLAPI->getWinHeigth();
		if (winWidth == 0) winWidth = 640;
		if (winHeight == 0) winHeight = 480;

		dev = MTL_CreateDevice(g_vfs, g_core);
		if (dev == 0 || dev->init(g_sharedSDLAPI->getWindowHandle(), winWidth, winHeight)) {
			if (dev) {
				MTL_DestroyDevice(dev);
				dev = 0;
			}
			g_core->Error(ERR_FATAL, "rbMetal_c::init: Failed to initialize Metal RHI device");
			return;
		}

		const byte whitePixel[4] = { 255, 255, 255, 255 };
		whiteTex = dev->createTexture2DRGBA(whitePixel, 1, 1);
		if (whiteTex == 0) {
			g_core->Error(ERR_FATAL, "rbMetal_c::init: Failed to create default white texture");
			return;
		}

		activeColorFmt = dev->getSwapChainColorFormat();
		activeHasDS = true;
		st.initDefaults(RB_CLIP_D3D10_11_METAL, winWidth, winHeight);
		backendInitialized = true;
	}

	virtual void shutdown(bool destroyWindow) {
		if (!backendInitialized) return;
		AUTOCVAR_UnregisterAutoCvars();

		for (u32 i = 0; i < 3; i++) sunShadowRT[i].destroy(dev);
		spotShadowRT.destroy(dev);
		for (u32 i = 0; i < 6; i++) pointShadowRT[i].destroy(dev);
		screenRT.destroy(dev);
		screenRT2.destroy(dev);
		quarterRT.destroy(dev);

		if (whiteTex && dev) {
			dev->destroyTexture(whiteTex);
			whiteTex = 0;
		}
		if (dev) {
			dev->shutdown();
			MTL_DestroyDevice(dev);
			dev = 0;
		}
		if (destroyWindow && g_sharedSDLAPI) {
			g_sharedSDLAPI->shutdown();
		}
		backendInitialized = false;
	}
};

mtlBackendOcclusionQuery_c::~mtlBackendOcclusionQuery_c() {
	if (rhiQuery && owner && owner->dev) {
		owner->dev->destroyOcclusionQuery(rhiQuery);
	}
	rhiQuery = 0;
}

bool mtlBackendOcclusionQuery_c::isResultAvailable() const {
	if (rhiQuery == 0) return true;
	if (rhiQuery->isResultAvailable()) {
		prevResult = rhiQuery->getNumSamplesPassed();
		return true;
	}
	return false;
}

u32 mtlBackendOcclusionQuery_c::getNumSamplesPassed() const {
	if (rhiQuery == 0) return prevResult;
	prevResult = rhiQuery->getNumSamplesPassed();
	return prevResult;
}

u32 mtlBackendOcclusionQuery_c::waitForLatestResult() const {
	if (rhiQuery == 0) return prevResult;
	prevResult = rhiQuery->waitForLatestResult();
	return prevResult;
}

void mtlBackendOcclusionQuery_c::assignSphereQuery(const vec3_c &center, float radius) {
	if (owner == 0 || owner->dev == 0 || rhiQuery == 0) return;
	owner->stopDrawingShadowVolumes();
	const rVertexBuffer_c *sphereVB = 0;
	const rIndexBuffer_c *sphereIB = 0;
	RB_GetTransformedSphereMesh(center, radius, 12, 12, &sphereVB, &sphereIB);

	rbEvaluatedStage_s desc;
	RB_EvaluateSimple3DDraw(owner->st, 0, RB_SHADER_DEPTH_PASS, desc);
	desc.colorMask[0] = desc.colorMask[1] = desc.colorMask[2] = desc.colorMask[3] = false;
	desc.depthWrite = false;
	desc.cullType = CT_TWO_SIDED;
	if (owner->bindStageAndShader(desc)) return;

	owner->dev->beginOcclusionQuery(rhiQuery);
	owner->drawIndexed3DBuffers(*sphereVB, *sphereIB);
	owner->dev->endOcclusionQuery(rhiQuery);
}

static rbMetal_c g_staticMetalBackend;

void ShareAPIs(iFaceMgrAPI_i *iFMA) {
	g_iFaceMan = iFMA;

	g_iFaceMan->registerInterface((iFaceBase_i *)(void *)&g_staticMetalBackend, RENDERER_BACKEND_API_IDENTSTR);

	g_iFaceMan->registerIFaceUser(&g_vfs, VFS_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_cvars, CVARS_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_core, CORE_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_inputSystem, INPUT_SYSTEM_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_sharedSDLAPI, SHARED_SDL_API_IDENTSTRING);
	g_iFaceMan->registerIFaceUser(&rb, RENDERER_BACKEND_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_ms, MATERIALSYSTEM_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&rf, RENDERER_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_img, IMG_API_IDENTSTR);
}

qioModule_e IFM_GetCurModule() {
	return QMD_REF_BACKEND_METAL;
}
