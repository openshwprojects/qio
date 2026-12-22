/*
============================================================================
Copyright (C) 2012-2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// backEndDX9API.cpp - DirectX 9 renderer backend on unified backEndShared architecture
#include "dx9_local.h"
#include "dx9_shader.h"

#include "../backEndShared/rbUniformData.h"
#include "../backEndShared/rbSharedState.h"
#include "../backEndShared/rbStageEvaluator.h"
#include "../backEndShared/rbProceduralMesh.h"
#include "../backEndShared/rbImageUtils.h"
#include "../backEndShared/rbD3DCompiler.h"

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

#pragma comment(lib, "d3d9.lib")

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

IDirect3D9 *pD3D = 0;
IDirect3DDevice9 *pDev = 0;

// Full 68-byte rVert_c vertex declaration (with RGBA UBYTE4N color + tangent + binormal)
static const D3DVERTEXELEMENT9 g_dx9Vert3DDecl[] = {
	{ 0,  0, D3DDECLTYPE_FLOAT3,  D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
	{ 0, 12, D3DDECLTYPE_FLOAT3,  D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL,   0 },
	{ 0, 24, D3DDECLTYPE_UBYTE4N, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR,    0 },
	{ 0, 28, D3DDECLTYPE_FLOAT2,  D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
	{ 0, 36, D3DDECLTYPE_FLOAT2,  D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1 },
	{ 0, 44, D3DDECLTYPE_FLOAT3,  D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TANGENT,  0 },
	{ 0, 56, D3DDECLTYPE_FLOAT3,  D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BINORMAL, 0 },
	D3DDECL_END()
};

// 20-byte r2dVert_s vertex declaration
static const D3DVERTEXELEMENT9 g_dx9Vert2DDecl[] = {
	{ 0,  0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
	{ 0, 12, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
	D3DDECL_END()
};

// 16-byte hashVec3_c shadow volume vertex declaration
static const D3DVERTEXELEMENT9 g_dx9VertShadowDecl[] = {
	{ 0,  0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
	D3DDECL_END()
};

struct dx9RenderTarget_s {
	IDirect3DTexture9 *colorTex;
	IDirect3DSurface9 *colorSurf;
	IDirect3DSurface9 *depthSurf;
	D3DFORMAT colorFmt;
	u32 w, h;

	dx9RenderTarget_s() : colorTex(0), colorSurf(0), depthSurf(0), colorFmt(D3DFMT_A8R8G8B8), w(0), h(0) {}
	~dx9RenderTarget_s() { destroy(); }

	void destroy() {
		if (depthSurf) { depthSurf->Release(); depthSurf = 0; }
		if (colorSurf) { colorSurf->Release(); colorSurf = 0; }
		if (colorTex)  { colorTex->Release();  colorTex = 0;  }
		w = h = 0;
	}

	bool ensureCreated(u32 newW, u32 newH, D3DFORMAT fmt, bool needDepthStencil) {
		if (colorTex && colorSurf && w == newW && h == newH && colorFmt == fmt) {
			return false;
		}
		destroy();
		if (pDev == 0 || newW == 0 || newH == 0) {
			return true;
		}
		HRESULT hr = pDev->CreateTexture(newW, newH, 1, D3DUSAGE_RENDERTARGET, fmt, D3DPOOL_DEFAULT, &colorTex, 0);
		if (FAILED(hr) || colorTex == 0) {
			return true;
		}
		hr = colorTex->GetSurfaceLevel(0, &colorSurf);
		if (FAILED(hr) || colorSurf == 0) {
			destroy();
			return true;
		}
		if (needDepthStencil) {
			hr = pDev->CreateDepthStencilSurface(newW, newH, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &depthSurf, 0);
			if (FAILED(hr) || depthSurf == 0) {
				destroy();
				return true;
			}
		}
		colorFmt = fmt;
		w = newW;
		h = newH;
		return false;
	}
};

static DWORD DX9_MapBlendMode(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return D3DBLEND_ZERO;
		case BM_ONE:                 return D3DBLEND_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return D3DBLEND_INVSRCCOLOR;
		case BM_ONE_MINUS_DST_COLOR: return D3DBLEND_INVDESTCOLOR;
		case BM_ONE_MINUS_SRC_ALPHA: return D3DBLEND_INVSRCALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return D3DBLEND_INVDESTALPHA;
		case BM_DST_COLOR:           return D3DBLEND_DESTCOLOR;
		case BM_DST_ALPHA:           return D3DBLEND_DESTALPHA;
		case BM_SRC_COLOR:           return D3DBLEND_SRCCOLOR;
		case BM_SRC_ALPHA:           return D3DBLEND_SRCALPHA;
		case BM_SRC_ALPHA_SATURATE:  return D3DBLEND_SRCALPHASAT;
		default:                     return D3DBLEND_ONE;
	}
}

class rbDX9_c;

class dx9OcclusionQuery_c : public occlusionQueryAPI_i {
	IDirect3DQuery9 *query;
	rbDX9_c *owner;
	bool waiting;
	mutable u32 lastResult;
public:
	dx9OcclusionQuery_c(rbDX9_c *inOwner);
	virtual ~dx9OcclusionQuery_c();
	bool initQuery();
	virtual bool isResultAvailable() const;
	virtual u32 getNumSamplesPassed() const;
	virtual void assignSphereQuery(const vec3_c &center, float radius);
	virtual u32 getPreviousResult() const { return lastResult; }
	virtual u32 waitForLatestResult() const;
};

class rbDX9_c : public rbAPI_i {
	friend class dx9OcclusionQuery_c;

	rbSharedState_c st;
	HWND hWnd;
	u32 winWidth, winHeight;
	bool backendInitialized;
	bool inScene;
	bool bDrawingShadowVolumes;
	bool stencilTestEnabled;
	D3DCAPS9 devCaps;
	str gpuInfoString;

	IDirect3DVertexDeclaration9 *vert3DDecl;
	IDirect3DVertexDeclaration9 *vert2DDecl;
	IDirect3DVertexDeclaration9 *vertShadowDecl;
	IDirect3DTexture9 *whiteTex;

	IDirect3DSurface9 *mainBackBuffer;
	IDirect3DSurface9 *mainDepthStencil;

	dx9RenderTarget_s sunShadowRT[3];
	dx9RenderTarget_s spotShadowRT;
	dx9RenderTarget_s pointShadowRT[6];
	dx9RenderTarget_s screenRT;
	dx9RenderTarget_s screenRT2;
	dx9RenderTarget_s quarterRT;

	rVertexBuffer_c stageVerts;
	rVertexBuffer_c deformVerts;
	rIndexBuffer_c deformIndices;
	rVertexBuffer_c procVerts;
	rIndexBuffer_c procIndices;
	arraySTD_c<rVert_c> procLines;

public:
	rbDX9_c() {
		hWnd = 0;
		winWidth = 640;
		winHeight = 480;
		backendInitialized = false;
		inScene = false;
		bDrawingShadowVolumes = false;
		stencilTestEnabled = false;
		vert3DDecl = 0;
		vert2DDecl = 0;
		vertShadowDecl = 0;
		whiteTex = 0;
		mainBackBuffer = 0;
		mainDepthStencil = 0;
	}

	virtual backEndType_e getType() const {
		return BET_DX9;
	}
	virtual const char *getBackendInfoStr() const {
		return gpuInfoString.c_str();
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

	bool createWhiteTexture() {
		if (whiteTex) return false;
		HRESULT hr = pDev->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &whiteTex, 0);
		if (FAILED(hr) || whiteTex == 0) return true;
		D3DLOCKED_RECT lr;
		if (SUCCEEDED(whiteTex->LockRect(0, &lr, 0, 0))) {
			*((DWORD *)lr.pBits) = 0xFFFFFFFFu;
			whiteTex->UnlockRect(0);
		}
		return false;
	}

	void applyViewport(u32 w, u32 h, float minZ, float maxZ) {
		if (pDev == 0) return;
		D3DVIEWPORT9 vp;
		vp.X = 0;
		vp.Y = 0;
		vp.Width = w ? w : 1;
		vp.Height = h ? h : 1;
		vp.MinZ = minZ;
		vp.MaxZ = maxZ;
		pDev->SetViewport(&vp);
	}

	void applyCull(cullType_e ct) {
		// In OpenGL, CCW is front face (CT_FRONT_SIDED culls CCW, CT_BACK_SIDED culls CW).
		// In D3D9, D3DCULL_CCW culls counter-clockwise and D3DCULL_CW culls clockwise!
		if (ct == CT_TWO_SIDED) {
			pDev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		} else if (ct == CT_BACK_SIDED) {
			pDev->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
		} else {
			pDev->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
		}
	}

	void applyBlend(const blendDef_s &bd) {
		if (bd.isNonZero()) {
			pDev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
			pDev->SetRenderState(D3DRS_SRCBLEND, DX9_MapBlendMode(bd.src));
			pDev->SetRenderState(D3DRS_DESTBLEND, DX9_MapBlendMode(bd.dst));
		} else {
			pDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
		}
	}

	void applyColorMask(const bool mask[4]) {
		DWORD flags = 0;
		if (mask[0]) flags |= D3DCOLORWRITEENABLE_RED;
		if (mask[1]) flags |= D3DCOLORWRITEENABLE_GREEN;
		if (mask[2]) flags |= D3DCOLORWRITEENABLE_BLUE;
		if (mask[3]) flags |= D3DCOLORWRITEENABLE_ALPHA;
		pDev->SetRenderState(D3DRS_COLORWRITEENABLE, flags);
	}

	void applyPolygonOffset(float factor, float units) {
		float slopeBias = factor * 0.0001f;
		float constBias = units * 0.00001f;
		pDev->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, *((DWORD *)&slopeBias));
		pDev->SetRenderState(D3DRS_DEPTHBIAS, *((DWORD *)&constBias));
	}

	void bindTextureSlot(u32 slot, textureAPI_i *tex, bool useFallbackWhite) {
		IDirect3DTexture9 *d3dTex = tex ? (IDirect3DTexture9 *)tex->getInternalHandleV() : 0;
		if (d3dTex == 0 && useFallbackWhite) {
			d3dTex = whiteTex;
		}
		pDev->SetTexture(slot, d3dTex);
		if (d3dTex) {
			DWORD addr = D3DTADDRESS_WRAP;
			if (tex && (tex->getWrapMode() == TWM_CLAMP || tex->getWrapMode() == TWM_CLAMP_TO_EDGE)) {
				addr = D3DTADDRESS_CLAMP;
			}
			pDev->SetSamplerState(slot, D3DSAMP_ADDRESSU, addr);
			pDev->SetSamplerState(slot, D3DSAMP_ADDRESSV, addr);
			pDev->SetSamplerState(slot, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
			pDev->SetSamplerState(slot, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
			pDev->SetSamplerState(slot, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
		}
	}

	void bindShadowSlot(u32 slot, IDirect3DTexture9 *shadowTex) {
		pDev->SetTexture(slot, shadowTex ? shadowTex : whiteTex);
		pDev->SetSamplerState(slot, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
		pDev->SetSamplerState(slot, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
		pDev->SetSamplerState(slot, D3DSAMP_MINFILTER, D3DTEXF_POINT);
		pDev->SetSamplerState(slot, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
		pDev->SetSamplerState(slot, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	}

	bool bindStageAndShader(const rbEvaluatedStage_s &desc) {
		dx9Shader_c *sh = DX9_RegisterShader(desc.perm);
		if (sh == 0 || !sh->isValid()) {
			return true;
		}
		if (desc.disableStencilTest && stencilTestEnabled) {
			pDev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
			stencilTestEnabled = false;
		}

		applyViewport(st.viewPortWidth, st.viewPortHeight, desc.minDepth, desc.maxDepth);
		applyCull(desc.cullType);
		applyBlend(desc.blend);
		applyColorMask(desc.colorMask);
		applyPolygonOffset(desc.polygonOffsetFactor, desc.polygonOffsetUnits);
		pDev->SetRenderState(D3DRS_ZWRITEENABLE, desc.depthWrite ? TRUE : FALSE);

		bindTextureSlot(RB_TEXSLOT_COLORMAP, desc.textures[RB_TEXSLOT_COLORMAP], true);
		bindTextureSlot(RB_TEXSLOT_LIGHTMAP, desc.textures[RB_TEXSLOT_LIGHTMAP], false);
		bindTextureSlot(RB_TEXSLOT_BUMPMAP, desc.textures[RB_TEXSLOT_BUMPMAP], false);
		bindTextureSlot(RB_TEXSLOT_HEIGHTMAP, desc.textures[RB_TEXSLOT_HEIGHTMAP], false);
		bindTextureSlot(RB_TEXSLOT_DELUXEMAP, desc.textures[RB_TEXSLOT_DELUXEMAP], false);
		bindTextureSlot(RB_TEXSLOT_SPECULARMAP, desc.textures[RB_TEXSLOT_SPECULARMAP], false);

		IDirect3DCubeTexture9 *cubeD9 = desc.cubeMap ? (IDirect3DCubeTexture9 *)desc.cubeMap->getInternalHandleV() : 0;
		pDev->SetTexture(RB_TEXSLOT_CUBEMAP, cubeD9);
		if (cubeD9) {
			pDev->SetSamplerState(RB_TEXSLOT_CUBEMAP, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
			pDev->SetSamplerState(RB_TEXSLOT_CUBEMAP, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
			pDev->SetSamplerState(RB_TEXSLOT_CUBEMAP, D3DSAMP_ADDRESSW, D3DTADDRESS_CLAMP);
			pDev->SetSamplerState(RB_TEXSLOT_CUBEMAP, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
			pDev->SetSamplerState(RB_TEXSLOT_CUBEMAP, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
			pDev->SetSamplerState(RB_TEXSLOT_CUBEMAP, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
		}

		if (st.curLight && st.r_shadows == 2) {
			if (st.curLight->isSpotLight()) {
				bindShadowSlot(RB_TEXSLOT_SHADOW0, spotShadowRT.colorTex);
			} else {
				for (u32 s = 0; s < 6; s++) {
					bindShadowSlot(RB_TEXSLOT_SHADOW0 + s, pointShadowRT[s].colorTex);
				}
			}
		} else if (st.bHasSunLight && st.r_shadows == 2) {
			for (u32 l = 0; l < 3; l++) {
				bindShadowSlot(RB_TEXSLOT_SHADOW0 + l, sunShadowRT[l].colorTex);
			}
		}

		pDev->SetVertexShader(sh->vs);
		pDev->SetPixelShader(sh->ps);
		pDev->SetVertexShaderConstantF(0, (const float *)&desc.uniforms, RB_UNIFORM_DX9_FLOAT4_COUNT);
		pDev->SetPixelShaderConstantF(0, (const float *)&desc.uniforms, RB_UNIFORM_DX9_FLOAT4_COUNT);
		return false;
	}

	void drawIndexed3DBuffers(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (rb_ignoreDrawCalls3D.getInt() || verts.size() == 0 || indices.getNumIndices() == 0) {
			return;
		}
		pDev->SetVertexDeclaration(vert3DDecl);
		IDirect3DVertexBuffer9 *gpuVB = (IDirect3DVertexBuffer9 *)verts.getInternalHandleVoid();
		IDirect3DIndexBuffer9 *gpuIB = (IDirect3DIndexBuffer9 *)indices.getInternalHandleVoid();

		if (gpuVB && gpuIB) {
			pDev->SetStreamSource(0, gpuVB, 0, sizeof(rVert_c));
			pDev->SetIndices(gpuIB);
			pDev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, verts.size(), 0, indices.getNumTriangles());
			st.counters.c_gpuIndexBuffers++;
			st.counters.c_totalVertsVBO += verts.size();
			st.counters.c_totalTrisVBO += indices.getNumTriangles();
		} else {
			pDev->SetStreamSource(0, 0, 0, 0);
			pDev->SetIndices(0);
			pDev->DrawIndexedPrimitiveUP(
				D3DPT_TRIANGLELIST,
				0,
				verts.size(),
				indices.getNumTriangles(),
				indices.getArray(),
				indices.getDX9IndexType(),
				verts.getArray(),
				sizeof(rVert_c));
			st.counters.c_cpuIndexBuffers++;
		}
		st.counters.c_totalVerts += verts.size();
		st.counters.c_totalTris += indices.getNumTriangles();
	}

	void drawLineVertices(const rVert_c *lineVerts, u32 numVerts, const float *rgba) {
		if (pDev == 0 || lineVerts == 0 || numVerts < 2) return;
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (rgba) {
			desc.uniforms.materialColor[0] = rgba[0];
			desc.uniforms.materialColor[1] = rgba[1];
			desc.uniforms.materialColor[2] = rgba[2];
			desc.uniforms.materialColor[3] = 1.f;
		}
		if (bindStageAndShader(desc)) return;
		pDev->SetVertexDeclaration(vert3DDecl);
		pDev->SetStreamSource(0, 0, 0, 0);
		pDev->SetIndices(0);
		pDev->DrawPrimitiveUP(D3DPT_LINELIST, numVerts / 2, lineVerts, sizeof(rVert_c));
	}

	void stopDrawingShadowVolumes() {
		if (!bDrawingShadowVolumes) return;
		pDev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
		pDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		applyCull(CT_FRONT_SIDED);
		bool allColor[4] = { true, true, true, true };
		applyColorMask(allColor);
		pDev->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
		pDev->SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
		pDev->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
		pDev->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
		pDev->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
		pDev->SetRenderState(D3DRS_STENCILREF, 0);
		pDev->SetRenderState(D3DRS_STENCILMASK, 0xFF);
		pDev->SetRenderState(D3DRS_STENCILWRITEMASK, 0xFF);
		bDrawingShadowVolumes = false;
	}

	bool shouldUseScreenRT() const {
		return rb_forceBlur.getInt() != 0 || rb_forceBloom.getInt() != 0;
	}

	void bindActiveMainTarget() {
		if (shouldUseScreenRT() && !screenRT.ensureCreated(winWidth, winHeight, D3DFMT_A8R8G8B8, true)) {
			pDev->SetRenderTarget(0, screenRT.colorSurf);
			pDev->SetDepthStencilSurface(screenRT.depthSurf);
		} else {
			pDev->SetRenderTarget(0, mainBackBuffer);
			pDev->SetDepthStencilSurface(mainDepthStencil);
		}
	}

	float getActiveShadowMapSize() const {
		if (st.curLight) {
			if (st.curLight->isSpotLight() && spotShadowRT.w) return (float)spotShadowRT.w;
			if (!st.curLight->isSpotLight() && pointShadowRT[0].w) return (float)pointShadowRT[0].w;
			return (float)st.curShadowMapW;
		}
		if (st.bHasSunLight && sunShadowRT[0].w) return (float)sunShadowRT[0].w;
		return 1024.f;
	}

	// ---- rbAPI_i implementation ----
	virtual void setMaterial(mtrAPI_i *mat, textureAPI_i *lightmap, textureAPI_i *deluxemap) {
		st.setMaterial(mat, lightmap, deluxemap, rb_ignoreLightmaps.getInt() != 0);
	}
	virtual void unbindMaterial() {
		st.unbindMaterialState();
		if (pDev) {
			pDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
			applyPolygonOffset(0.f, 0.f);
		}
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
		if (pDev) {
			blendDef_s bd;
			bd.src = BM_ONE;
			bd.dst = BM_ONE;
			applyBlend(bd);
		}
	}
	virtual void setViewPort(u32 newWidth, u32 newHeight) {
		st.setViewPortSize(newWidth, newHeight);
		applyViewport(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
	}

	virtual void setCurLight(const rLightAPI_i *light) {
		if (st.curLight == light) return;
		st.curLight = light;
		if (pDev) {
			pDev->Clear(0, 0, D3DCLEAR_STENCIL, 0, 1.f, 0);
		}
	}

	virtual void setBDrawingSunShadowMapPass(bool bNewDrawingSunShadowMapPass, int newSunShadowMapLOD) {
		if (pDev == 0) return;
		if (st.bDrawingSunShadowMapPass == bNewDrawingSunShadowMapPass && st.shadowMapLOD == newSunShadowMapLOD) {
			return;
		}
		if (bNewDrawingSunShadowMapPass) {
			u32 smSize = 1024;
			if (rb_forceSunShadowMapSize.getInt() > 0) {
				smSize = (u32)rb_forceSunShadowMapSize.getInt();
			}
			int lod = (newSunShadowMapLOD < 0) ? 0 : ((newSunShadowMapLOD > 2) ? 2 : newSunShadowMapLOD);
			if (!sunShadowRT[lod].ensureCreated(smSize, smSize, D3DFMT_R32F, true)) {
				for (u32 s = 0; s < 3; s++) pDev->SetTexture(RB_TEXSLOT_SHADOW0 + s, 0);
				pDev->SetRenderTarget(0, sunShadowRT[lod].colorSurf);
				pDev->SetDepthStencilSurface(sunShadowRT[lod].depthSurf);
				applyViewport(smSize, smSize, 0.f, 1.f);
				bool allMask[4] = { true, true, true, true };
				applyColorMask(allMask);
				pDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
				pDev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFFFFFFu, 1.f, 0);
			}
			st.beginSunShadowPass(lod, smSize);
		} else {
			bindActiveMainTarget();
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			applyViewport(winWidth, winHeight, 0.f, 1.f);
		}
	}

	virtual void setCurrentDrawCallCubeMapSide(int iCubeSide) {
		if (pDev == 0 || iCubeSide == st.curCubeMapSide) return;
		if (iCubeSide == -1) {
			bindActiveMainTarget();
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			applyViewport(winWidth, winHeight, 0.f, 1.f);
			return;
		}
		for (u32 s = 0; s < 6; s++) pDev->SetTexture(RB_TEXSLOT_SHADOW0 + s, 0);
		dx9RenderTarget_s *target = (st.curLight && st.curLight->isSpotLight()) ? &spotShadowRT : &pointShadowRT[iCubeSide];
		if (!target->ensureCreated(st.curShadowMapW, st.curShadowMapH, D3DFMT_R32F, true)) {
			pDev->SetRenderTarget(0, target->colorSurf);
			pDev->SetDepthStencilSurface(target->depthSurf);
			applyViewport(st.curShadowMapW, st.curShadowMapH, 0.f, 1.f);
			bool allMask[4] = { true, true, true, true };
			applyColorMask(allMask);
			pDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
			pDev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFFFFFFu, 1.f, 0);
		}
		st.beginPointOrSpotShadowPass(iCubeSide);
	}

	virtual void beginFrame() {
		if (pDev == 0) return;
		bindActiveMainTarget();
		applyViewport(winWidth, winHeight, 0.f, 1.f);
		bool allMask[4] = { true, true, true, true };
		applyColorMask(allMask);
		pDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
		pDev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, D3DCOLOR_ARGB(0, 0, 0, 0), 1.f, 0);
		if (SUCCEEDED(pDev->BeginScene())) {
			inScene = true;
		}
		st.beginFrame(g_ms);
	}

	virtual void endFrame() {
		if (pDev == 0) return;
		stopDrawingShadowVolumes();
		if (inScene) {
			pDev->EndScene();
			inScene = false;
		}
		pDev->Present(0, 0, 0, 0);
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
		if (pDev == 0) return;
		pDev->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
		pDev->Clear(0, 0, D3DCLEAR_ZBUFFER, 0, 1.f, 0);
	}

	void drawPostProcessQuad(IDirect3DTexture9 *src0, IDirect3DTexture9 *src1, s32 postMode, u32 targetW, u32 targetH) {
		rbShaderPermutation_s perm;
		perm.shaderType = RB_SHADER_2D;
		perm.postProcessMode = postMode;
		dx9Shader_c *sh = DX9_RegisterShader(perm);
		if (sh == 0 || !sh->isValid()) return;

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		applyViewport(targetW, targetH, 0.f, 1.f);
		pDev->SetRenderState(D3DRS_ZENABLE, FALSE);
		pDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
		pDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
		applyCull(CT_TWO_SIDED);

		pDev->SetTexture(0, src0);
		pDev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
		pDev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
		pDev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
		pDev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
		pDev->SetTexture(1, src1);
		if (src1) {
			pDev->SetSamplerState(1, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
			pDev->SetSamplerState(1, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
			pDev->SetSamplerState(1, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
			pDev->SetSamplerState(1, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
		}

		pDev->SetVertexShader(sh->vs);
		pDev->SetPixelShader(sh->ps);
		pDev->SetVertexShaderConstantF(0, (const float *)&u, RB_UNIFORM_DX9_FLOAT4_COUNT);
		pDev->SetPixelShaderConstantF(0, (const float *)&u, RB_UNIFORM_DX9_FLOAT4_COUNT);

		r2dVert_s quad[4];
		u16 idx[6];
		RB_BuildFullScreenQuad2D((float)winWidth, (float)winHeight, false, quad, idx);
		pDev->SetVertexDeclaration(vert2DDecl);
		pDev->SetStreamSource(0, 0, 0, 0);
		pDev->SetIndices(0);
		pDev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, idx, D3DFMT_INDEX16, quad, sizeof(r2dVert_s));
		pDev->SetTexture(1, 0);
	}

	virtual void setup2DView() {
		if (pDev == 0) return;
		stopDrawingShadowVolumes();
		pDev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
		stencilTestEnabled = false;
		st.setup2DView(winWidth, winHeight);

		if (shouldUseScreenRT() && screenRT.colorTex) {
			screenRT2.ensureCreated(winWidth, winHeight, D3DFMT_A8R8G8B8, false);
			if (rb_forceBloom.getInt() == 0) {
				pDev->SetRenderTarget(0, screenRT2.colorSurf);
				pDev->SetDepthStencilSurface(0);
				drawPostProcessQuad(screenRT.colorTex, 0, RBPOST_BLUR_H, winWidth, winHeight);

				pDev->SetRenderTarget(0, mainBackBuffer);
				pDev->SetDepthStencilSurface(mainDepthStencil);
				drawPostProcessQuad(screenRT2.colorTex, 0, RBPOST_BLUR_V, winWidth, winHeight);
			} else {
				quarterRT.ensureCreated(winWidth > 4 ? winWidth / 4 : 1, winHeight > 4 ? winHeight / 4 : 1, D3DFMT_A8R8G8B8, false);
				pDev->StretchRect(screenRT.colorSurf, 0, quarterRT.colorSurf, 0, D3DTEXF_LINEAR);

				pDev->SetRenderTarget(0, screenRT2.colorSurf);
				pDev->SetDepthStencilSurface(0);
				drawPostProcessQuad(screenRT.colorTex, quarterRT.colorTex, RBPOST_BLOOM, winWidth, winHeight);

				pDev->SetRenderTarget(0, screenRT.colorSurf);
				drawPostProcessQuad(screenRT2.colorTex, 0, RBPOST_BLUR_H, winWidth, winHeight);

				pDev->SetRenderTarget(0, mainBackBuffer);
				pDev->SetDepthStencilSurface(mainDepthStencil);
				drawPostProcessQuad(screenRT.colorTex, 0, RBPOST_BLUR_V, winWidth, winHeight);
			}
		}

		applyViewport(winWidth, winHeight, 0.f, 1.f);
		pDev->SetRenderState(D3DRS_ZENABLE, FALSE);
		applyPolygonOffset(0.f, 0.f);
		applyCull(CT_TWO_SIDED);
	}

	virtual void setup3DView(const vec3_c &newCamPos, const axis_c &camAxis) {
		st.setup3DView(newCamPos, camAxis);
		if (pDev) {
			pDev->SetRenderState(D3DRS_ZENABLE, TRUE);
			pDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		}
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
		if (pDev == 0 || verts == 0 || indices == 0 || numVerts == 0 || numIndices < 3) return;
		stopDrawingShadowVolumes();

		u32 numStages = (st.lastMat && st.lastMat->getNumStages() > 0) ? st.lastMat->getNumStages() : 1;
		pDev->SetVertexDeclaration(vert2DDecl);
		pDev->SetStreamSource(0, 0, 0, 0);
		pDev->SetIndices(0);

		for (u32 i = 0; i < numStages; i++) {
			rbEvaluatedStage_s desc;
			RB_Evaluate2DStage(st, i, desc);
			if (desc.skipStage) continue;
			if (bindStageAndShader(desc)) continue;
			pDev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, numVerts, numIndices / 3, indices, D3DFMT_INDEX16, verts, sizeof(r2dVert_s));
		}
	}

	void drawWireframeOverlay(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, bool noDepth) {
		bool savedStencil = stencilTestEnabled;
		if (savedStencil) pDev->SetRenderState(D3DRS_STENCILENABLE, FALSE);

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
		if (!bindStageAndShader(desc)) {
			pDev->SetRenderState(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
			drawIndexed3DBuffers(verts, indices);
			pDev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
		}
		applyViewport(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
		if (savedStencil) pDev->SetRenderState(D3DRS_STENCILENABLE, TRUE);
	}

	virtual void drawElements(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (pDev == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;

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
				// Signal depthPass.hlsl to output linear z/w into R32F color target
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
		if (pDev == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		drawWireframeOverlay(verts, indices, false);
	}

	virtual void drawElementsWithSingleTexture(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, textureAPI_i *tex) {
		if (pDev == 0 || tex == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		stopDrawingShadowVolumes();
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, tex, RB_SHADER_GENERIC, desc);
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(verts, indices);
		}
	}

	virtual void drawIndexedShadowVolume(const rPointBuffer_c *points, const rIndexBuffer_c *indices) {
		if (pDev == 0 || points == 0 || indices == 0 || points->size() == 0 || indices->getNumIndices() == 0) return;

		rbShaderPermutation_s perm;
		perm.shaderType = RB_SHADER_DEPTH_PASS;
		dx9Shader_c *sh = DX9_RegisterShader(perm);
		if (sh == 0 || !sh->isValid()) return;

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		u.materialColor[0] = 1.f;
		u.materialColor[1] = 1.f;
		u.materialColor[2] = 0.f;
		u.materialColor[3] = 0.5f;

		pDev->SetVertexShader(sh->vs);
		pDev->SetPixelShader(sh->ps);
		pDev->SetVertexShaderConstantF(0, (const float *)&u, RB_UNIFORM_DX9_FLOAT4_COUNT);
		pDev->SetPixelShaderConstantF(0, (const float *)&u, RB_UNIFORM_DX9_FLOAT4_COUNT);
		pDev->SetVertexDeclaration(vertShadowDecl);
		pDev->SetStreamSource(0, 0, 0, 0);
		pDev->SetIndices(0);

		if (rb_showShadowVolumes.getInt()) {
			blendDef_s bd; bd.src = BM_ONE; bd.dst = BM_ONE;
			applyBlend(bd);
			bool allColor[4] = { true, true, true, true };
			applyColorMask(allColor);
			pDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
			pDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
			applyCull(CT_FRONT_SIDED);
			if (rb_showShadowVolumes.getInt() == 2) pDev->SetRenderState(D3DRS_FILLMODE, D3DFILL_WIREFRAME);
			pDev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, points->size(), indices->getNumTriangles(),
				indices->getArray(), indices->getDX9IndexType(), points->getArray(), sizeof(hashVec3_c));
			pDev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
			return;
		}

		if (!bDrawingShadowVolumes) {
			bool noColor[4] = { false, false, false, false };
			applyColorMask(noColor);
			pDev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
			pDev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
			pDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESS);
			pDev->SetRenderState(D3DRS_STENCILENABLE, TRUE);
			pDev->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
			pDev->SetRenderState(D3DRS_STENCILREF, 0);
			pDev->SetRenderState(D3DRS_STENCILMASK, 0xFF);
			pDev->SetRenderState(D3DRS_STENCILWRITEMASK, 0xFF);
			stencilTestEnabled = true;
			bDrawingShadowVolumes = true;
		}

		// Two-pass depth-fail shadow volume matching gl_main.cpp
		applyCull(CT_BACK_SIDED);
		pDev->SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
		pDev->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_INCR);
		pDev->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
		pDev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, points->size(), indices->getNumTriangles(),
			indices->getArray(), indices->getDX9IndexType(), points->getArray(), sizeof(hashVec3_c));

		applyCull(CT_FRONT_SIDED);
		pDev->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_DECR);
		pDev->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, points->size(), indices->getNumTriangles(),
			indices->getArray(), indices->getDX9IndexType(), points->getArray(), sizeof(hashVec3_c));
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
		if (pDev == 0) return 0;
		dx9OcclusionQuery_c *q = new dx9OcclusionQuery_c(this);
		if (q->initQuery()) {
			delete q;
			return 0;
		}
		return q;
	}

	virtual byte *getScreenShotRGB(u32 *w, u32 *h) const {
		if (pDev == 0) return 0;
		IDirect3DSurface9 *rt = 0;
		if (FAILED(pDev->GetRenderTarget(0, &rt)) || rt == 0) {
			return 0;
		}
		D3DSURFACE_DESC desc;
		rt->GetDesc(&desc);
		IDirect3DSurface9 *sysSurf = 0;
		HRESULT hr = pDev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &sysSurf, 0);
		if (FAILED(hr) || sysSurf == 0) {
			rt->Release();
			return 0;
		}
		hr = pDev->GetRenderTargetData(rt, sysSurf);
		rt->Release();
		if (FAILED(hr)) {
			sysSurf->Release();
			return 0;
		}
		D3DLOCKED_RECT lr;
		if (FAILED(sysSurf->LockRect(&lr, 0, D3DLOCK_READONLY))) {
			sysSurf->Release();
			return 0;
		}
		const u32 outW = (st.viewPortWidth <= desc.Width) ? st.viewPortWidth : desc.Width;
		const u32 outH = (st.viewPortHeight <= desc.Height) ? st.viewPortHeight : desc.Height;
		byte *rgb = RB_AllocBottomUpRGBFromTopDown32((const byte *)lr.pBits, (u32)lr.Pitch, outW, outH, true);
		sysSurf->UnlockRect();
		sysSurf->Release();
		if (w) *w = outW;
		if (h) *h = outH;
		return rgb;
	}
	virtual void freeScreenShotData(byte *b) {
		delete[] b;
	}

	virtual void uploadTextureRGBA(textureAPI_i *out, const byte *data, u32 w, u32 h) {
		if (out == 0) return;
		out->setWidth(w);
		out->setHeight(h);
		if (pDev == 0 || data == 0 || w == 0 || h == 0) {
			out->setInternalHandleV(0);
			return;
		}
		if (out->getInternalHandleV()) {
			freeTextureData(out);
		}
		arraySTD_c<byte> mipBytes;
		arraySTD_c<rbMipLevel_s> mipDescs;
		RB_BuildMipChainRGBA(data, w, h, mipBytes, mipDescs, true);

		IDirect3DTexture9 *tex = 0;
		HRESULT hr = pDev->CreateTexture(w, h, mipDescs.size(), 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, 0);
		if (FAILED(hr) || tex == 0) {
			if (g_core) g_core->RedWarning("rbDX9_c::uploadTextureRGBA: CreateTexture(%ux%u) failed\n", w, h);
			out->setInternalHandleV(0);
			return;
		}
		for (u32 level = 0; level < mipDescs.size(); level++) {
			const rbMipLevel_s &m = mipDescs[level];
			D3DLOCKED_RECT lr;
			if (SUCCEEDED(tex->LockRect(level, &lr, 0, 0))) {
				RB_CopyRowsRGBA(mipBytes.getArray() + m.byteOffset, m.width, m.height, (byte *)lr.pBits, (u32)lr.Pitch, false);
				tex->UnlockRect(level);
			}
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
		IDirect3DTexture9 *d9 = (IDirect3DTexture9 *)tex->getInternalHandleV();
		if (d9) {
			d9->Release();
			tex->setInternalHandleV(0);
		}
	}

	virtual bool readTextureDataRGBA(textureAPI_i *tex, byte *out) {
		if (tex == 0 || out == 0) return true;
		IDirect3DTexture9 *d9 = (IDirect3DTexture9 *)tex->getInternalHandleV();
		if (d9 == 0) return true;
		D3DLOCKED_RECT lr;
		if (FAILED(d9->LockRect(0, &lr, 0, D3DLOCK_READONLY))) return true;
		RB_ReadRowsToRGBA((const byte *)lr.pBits, (u32)lr.Pitch, tex->getWidth(), tex->getHeight(), out, true);
		d9->UnlockRect(0);
		return false;
	}

	virtual bool setTextureDataRGBA(textureAPI_i *tex, byte *in) {
		if (tex == 0 || in == 0) return true;
		uploadTextureRGBA(tex, in, tex->getWidth(), tex->getHeight());
		return tex->getInternalHandleV() == 0;
	}

	virtual bool uploadCubeMap(cubeMapAPI_i *out, const imageData_s *in) {
		if (out == 0 || in == 0 || pDev == 0) return true;
		if (out->getInternalHandleV()) {
			freeCubeMap(out);
		}
		const u32 edge = in[0].w;
		if (edge == 0) return true;
		const u32 mipCount = RB_CalcMipLevelCount(edge, edge);
		IDirect3DCubeTexture9 *cube = 0;
		HRESULT hr = pDev->CreateCubeTexture(edge, mipCount, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube, 0);
		if (FAILED(hr) || cube == 0) {
			if (g_core) g_core->RedWarning("rbDX9_c::uploadCubeMap: CreateCubeTexture failed\n");
			return true;
		}
		arraySTD_c<byte> mipBytes;
		arraySTD_c<rbMipLevel_s> mipDescs;
		for (u32 face = 0; face < 6; face++) {
			RB_BuildMipChainRGBA(in[face].pic, in[face].w, in[face].h, mipBytes, mipDescs, true);
			for (u32 level = 0; level < mipDescs.size() && level < mipCount; level++) {
				IDirect3DSurface9 *surf = 0;
				if (SUCCEEDED(cube->GetCubeMapSurface((D3DCUBEMAP_FACES)(D3DCUBEMAP_FACE_POSITIVE_X + face), level, &surf)) && surf) {
					D3DLOCKED_RECT lr;
					if (SUCCEEDED(surf->LockRect(&lr, 0, 0))) {
						const rbMipLevel_s &m = mipDescs[level];
						RB_CopyRowsRGBA(mipBytes.getArray() + m.byteOffset, m.width, m.height, (byte *)lr.pBits, (u32)lr.Pitch, false);
						surf->UnlockRect();
					}
					surf->Release();
				}
			}
		}
		out->setInternalHandleV(cube);
		return false;
	}

	virtual void freeCubeMap(cubeMapAPI_i *cm) {
		if (cm == 0) return;
		IDirect3DCubeTexture9 *cube = (IDirect3DCubeTexture9 *)cm->getInternalHandleV();
		if (cube) {
			cube->Release();
			cm->setInternalHandleV(0);
		}
	}

	virtual bool createVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || pDev == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyVBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;
		IDirect3DVertexBuffer9 *vbo = 0;
		HRESULT hr = pDev->CreateVertexBuffer(bytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &vbo, 0);
		if (FAILED(hr) || vbo == 0) return true;
		void *dst = 0;
		if (FAILED(vbo->Lock(0, 0, &dst, 0))) {
			vbo->Release();
			return true;
		}
		memcpy(dst, ptr->getArray(), bytes);
		vbo->Unlock();
		ptr->setInternalHandleVoid(vbo);
		return false;
	}

	virtual bool destroyVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		IDirect3DVertexBuffer9 *vbo = (IDirect3DVertexBuffer9 *)ptr->getInternalHandleVoid();
		vbo->Release();
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual bool createIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || pDev == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyIBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;
		IDirect3DIndexBuffer9 *ibo = 0;
		HRESULT hr = pDev->CreateIndexBuffer(bytes, D3DUSAGE_WRITEONLY, ptr->getDX9IndexType(), D3DPOOL_MANAGED, &ibo, 0);
		if (FAILED(hr) || ibo == 0) return true;
		void *dst = 0;
		if (FAILED(ibo->Lock(0, 0, &dst, 0))) {
			ibo->Release();
			return true;
		}
		memcpy(dst, ptr->getArray(), bytes);
		ibo->Unlock();
		ptr->setInternalHandleVoid(ibo);
		return false;
	}

	virtual bool destroyIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		IDirect3DIndexBuffer9 *ibo = (IDirect3DIndexBuffer9 *)ptr->getInternalHandleVoid();
		ibo->Release();
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual void init(bool bCreateWindow) {
		QIO_PROFILE_SCOPE("DX9.Init", g_core->Milliseconds);
		if (backendInitialized) {
			return;
		}
		AUTOCVAR_RegisterAutoCvars();

		if (bCreateWindow) {
			g_sharedSDLAPI->init();
		}
		winWidth = g_sharedSDLAPI->getWinWidth();
		winHeight = g_sharedSDLAPI->getWinHeigth();
		hWnd = (HWND)g_sharedSDLAPI->getWindowHandle();
		if (hWnd == 0) {
			hWnd = GetActiveWindow();
		}

		pD3D = Direct3DCreate9(D3D_SDK_VERSION);
		if (pD3D == 0) {
			g_core->Error(ERR_FATAL, "rbDX9_c::init: Direct3DCreate9 failed");
			return;
		}

		D3DADAPTER_IDENTIFIER9 adapterId;
		ZeroMemory(&adapterId, sizeof(adapterId));
		pD3D->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &adapterId);

		D3DPRESENT_PARAMETERS d3dpp;
		ZeroMemory(&d3dpp, sizeof(d3dpp));
		d3dpp.SwapEffect = D3DSWAPEFFECT_DISCARD;
		d3dpp.Windowed = TRUE;
		d3dpp.BackBufferFormat = D3DFMT_UNKNOWN;
		d3dpp.BackBufferWidth = winWidth ? winWidth : 640;
		d3dpp.BackBufferHeight = winHeight ? winHeight : 480;
		d3dpp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
		d3dpp.EnableAutoDepthStencil = TRUE;
		d3dpp.AutoDepthStencilFormat = D3DFMT_D24S8;
		d3dpp.hDeviceWindow = hWnd;

		const char *devModeLabel = "HAL";
		HRESULT hr = pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hWnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &d3dpp, &pDev);
		if (FAILED(hr) || pDev == 0) {
			hr = pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hWnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, &pDev);
		}
		if (FAILED(hr) || pDev == 0) {
			// Official Microsoft D3D9On12 + WARP CPU rasterizer fallback when no hardware WDDM adapter is present (e.g. headless CI)
			struct qioD3D9On12Args_s {
				BOOL Enable9On12;
				IUnknown *pD3D12Device;
				IUnknown *ppD3D12Queues[2];
				UINT NumQueues;
				UINT NodeMask;
			};
			typedef HRESULT (WINAPI *pfnCreateDXGIFactory1_t)(REFIID, void **);
			typedef HRESULT (WINAPI *pfnD3D12CreateDevice_t)(IUnknown *, int, REFIID, void **);
			typedef IDirect3D9 *(WINAPI *pfnDirect3DCreate9On12_t)(UINT, qioD3D9On12Args_s *, UINT);

			// IDXGIFactory4 {1bc6ea02-ef36-464f-bf0c-21ca39e5168a}, vtable slot 27 = EnumWarpAdapter
			static const GUID iidDXGIFactory4 = { 0x1bc6ea02, 0xef36, 0x464f, { 0xbf, 0x0c, 0x21, 0xca, 0x39, 0xe5, 0x16, 0x8a } };
			static const GUID iidIDXGIAdapter = { 0x2411e7e1, 0x12ac, 0x4ccf, { 0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0 } };
			static const GUID iidD3D12Device  = { 0x189819f1, 0x1db6, 0x4b57, { 0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7 } };

			HMODULE hDXGI = LoadLibraryA("dxgi.dll");
			HMODULE hD3D12 = LoadLibraryA("d3d12.dll");
			HMODULE hD3D9Mod = GetModuleHandleA("d3d9.dll");
			pfnCreateDXGIFactory1_t pCreateFactory1 = hDXGI ? (pfnCreateDXGIFactory1_t)GetProcAddress(hDXGI, "CreateDXGIFactory1") : 0;
			pfnD3D12CreateDevice_t pD3D12Create = hD3D12 ? (pfnD3D12CreateDevice_t)GetProcAddress(hD3D12, "D3D12CreateDevice") : 0;
			pfnDirect3DCreate9On12_t pCreate9On12 = hD3D9Mod ? (pfnDirect3DCreate9On12_t)GetProcAddress(hD3D9Mod, "Direct3DCreate9On12") : 0;

			IUnknown *warpD3D12Dev = 0;
			if (pCreateFactory1 && pD3D12Create) {
				IUnknown *factory4 = 0;
				if (SUCCEEDED(pCreateFactory1(iidDXGIFactory4, (void **)&factory4)) && factory4) {
					typedef HRESULT (STDMETHODCALLTYPE *pfnEnumWarpAdapter_t)(IUnknown *, REFIID, void **);
					void **vtbl = *(void ***)factory4;
					pfnEnumWarpAdapter_t pEnumWarp = (pfnEnumWarpAdapter_t)vtbl[27];
					IUnknown *warpAdapter = 0;
					if (SUCCEEDED(pEnumWarp(factory4, iidIDXGIAdapter, (void **)&warpAdapter)) && warpAdapter) {
						// D3D_FEATURE_LEVEL_11_0 = 0xb000
						pD3D12Create(warpAdapter, 0xb000, iidD3D12Device, (void **)&warpD3D12Dev);
						warpAdapter->Release();
					}
					factory4->Release();
				}
			}

			if (pCreate9On12) {
				qioD3D9On12Args_s args;
				ZeroMemory(&args, sizeof(args));
				args.Enable9On12 = TRUE;
				args.pD3D12Device = warpD3D12Dev;
				IDirect3D9 *pD3D9On12 = pCreate9On12(D3D_SDK_VERSION, &args, 1);
				if (warpD3D12Dev) {
					warpD3D12Dev->Release();
					warpD3D12Dev = 0;
				}
				if (pD3D9On12) {
					HRESULT hr912 = pD3D9On12->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hWnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &d3dpp, &pDev);
					if (FAILED(hr912) || pDev == 0) {
						hr912 = pD3D9On12->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hWnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, &pDev);
					}
					if (SUCCEEDED(hr912) && pDev != 0) {
						pD3D->Release();
						pD3D = pD3D9On12;
						pD3D->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &adapterId);
						hr = hr912;
						devModeLabel = "D3D9On12-WARP";
					} else {
						pD3D9On12->Release();
					}
				}
			} else if (warpD3D12Dev) {
				warpD3D12Dev->Release();
			}
		}
		if (FAILED(hr) || pDev == 0) {
			// Standard Microsoft D3DDEVTYPE_REF reference rasterizer fallback (d3dref9.dll)
			hr = pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_REF, hWnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, &pDev);
			if (SUCCEEDED(hr) && pDev != 0) {
				devModeLabel = "REF";
			}
		}
		if (FAILED(hr) || pDev == 0) {
			g_core->Error(ERR_FATAL, "rbDX9_c::init: IDirect3D9::CreateDevice failed (0x%08x)", (unsigned int)hr);
			return;
		}

		ZeroMemory(&devCaps, sizeof(devCaps));
		pDev->GetDeviceCaps(&devCaps);

		pDev->GetRenderTarget(0, &mainBackBuffer);
		pDev->GetDepthStencilSurface(&mainDepthStencil);

		pDev->CreateVertexDeclaration(g_dx9Vert3DDecl, &vert3DDecl);
		pDev->CreateVertexDeclaration(g_dx9Vert2DDecl, &vert2DDecl);
		pDev->CreateVertexDeclaration(g_dx9VertShadowDecl, &vertShadowDecl);
		createWhiteTexture();

		st.initDefaults(RB_CLIP_D3D9, winWidth, winHeight);

		pDev->SetRenderState(D3DRS_ZENABLE, TRUE);
		pDev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
		pDev->SetRenderState(D3DRS_LIGHTING, FALSE);
		pDev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);

		gpuInfoString = "Direct3D 9 (SM 3.0, ";
		gpuInfoString.append(devModeLabel);
		gpuInfoString.append(")\nAdapter: ");
		gpuInfoString.append(adapterId.Description);
		gpuInfoString.append("\nDriver: ");
		gpuInfoString.append(adapterId.Driver);
		gpuInfoString.append("\n");
		g_core->Print("DX9_RENDERER [%s]: %s (%s)\n", devModeLabel, adapterId.Description, adapterId.Driver);

		backendInitialized = true;
	}

	virtual void shutdown(bool destroyWindow) {
		if (!backendInitialized) {
			return;
		}
		AUTOCVAR_UnregisterAutoCvars();
		DX9_ShutdownHLSLShaders();

		for (u32 i = 0; i < 3; i++) sunShadowRT[i].destroy();
		spotShadowRT.destroy();
		for (u32 i = 0; i < 6; i++) pointShadowRT[i].destroy();
		screenRT.destroy();
		screenRT2.destroy();
		quarterRT.destroy();

		if (whiteTex) { whiteTex->Release(); whiteTex = 0; }
		if (vert3DDecl) { vert3DDecl->Release(); vert3DDecl = 0; }
		if (vert2DDecl) { vert2DDecl->Release(); vert2DDecl = 0; }
		if (vertShadowDecl) { vertShadowDecl->Release(); vertShadowDecl = 0; }
		if (mainDepthStencil) { mainDepthStencil->Release(); mainDepthStencil = 0; }
		if (mainBackBuffer) { mainBackBuffer->Release(); mainBackBuffer = 0; }
		if (pDev) { pDev->Release(); pDev = 0; }
		if (pD3D) { pD3D->Release(); pD3D = 0; }
		hWnd = 0;

		if (destroyWindow && g_sharedSDLAPI) {
			g_sharedSDLAPI->shutdown();
		}
		backendInitialized = false;
	}

	virtual void prewarmShaders() {
		if (!backendInitialized || pDev == 0 || g_ms == 0) {
			return;
		}
		QIO_PROFILE_SCOPE("DX9.PrewarmShaders", g_core->Milliseconds);
		arraySTD_c<rbShaderPermutation_s> perms;
		RB_CollectPrewarmPermutations(st, g_ms, gpuTexGensSupported(), perms);
		for (u32 i = 0; i < perms.size(); i++) {
			DX9_RegisterShader(perms[i]);
		}
	}
};

dx9OcclusionQuery_c::dx9OcclusionQuery_c(rbDX9_c *inOwner) : query(0), owner(inOwner), waiting(false), lastResult(0xffffffffu) {}
dx9OcclusionQuery_c::~dx9OcclusionQuery_c() {
	if (query) {
		query->Release();
		query = 0;
	}
}
bool dx9OcclusionQuery_c::initQuery() {
	if (pDev == 0) return true;
	HRESULT hr = pDev->CreateQuery(D3DQUERYTYPE_OCCLUSION, &query);
	return FAILED(hr) || query == 0;
}
void dx9OcclusionQuery_c::assignSphereQuery(const vec3_c &center, float radius) {
	if (query == 0 || owner == 0 || pDev == 0) return;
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

	query->Issue(D3DISSUE_BEGIN);
	owner->drawIndexed3DBuffers(*sphereVB, *sphereIB);
	query->Issue(D3DISSUE_END);
	waiting = true;
}
bool dx9OcclusionQuery_c::isResultAvailable() const {
	if (!waiting || query == 0) return true;
	DWORD pixels = 0;
	HRESULT hr = query->GetData(&pixels, sizeof(DWORD), 0);
	if (hr == S_OK) {
		lastResult = (u32)pixels;
		return true;
	}
	return false;
}
u32 dx9OcclusionQuery_c::getNumSamplesPassed() const {
	if (!waiting || query == 0) return lastResult;
	DWORD pixels = 0;
	if (query->GetData(&pixels, sizeof(DWORD), D3DGETDATA_FLUSH) == S_OK) {
		lastResult = (u32)pixels;
	}
	return lastResult;
}
u32 dx9OcclusionQuery_c::waitForLatestResult() const {
	if (!waiting || query == 0) return lastResult;
	DWORD pixels = 0;
	while (query->GetData(&pixels, sizeof(DWORD), D3DGETDATA_FLUSH) == S_FALSE) {
		Sleep(0);
	}
	lastResult = (u32)pixels;
	return lastResult;
}

static rbDX9_c g_staticDX9Backend;

void ShareAPIs(iFaceMgrAPI_i *iFMA) {
	g_iFaceMan = iFMA;

	g_iFaceMan->registerInterface((iFaceBase_i *)(void *)&g_staticDX9Backend, RENDERER_BACKEND_API_IDENTSTR);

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
	return QMD_REF_BACKEND_DX9;
}
