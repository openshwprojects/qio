/*
============================================================================
Copyright (C) 2012-2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// backEndDX10API.cpp - DirectX 10 renderer backend on unified backEndShared architecture
#include "dx10_local.h"
#include "dx10_shader.h"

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

#pragma comment(lib, "d3d10.lib")
#pragma comment(lib, "dxgi.lib")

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

ID3D10Device *g_d3d10Dev = 0;

// Full 68-byte rVert_c input layout (with RGBA8 UNORM color + tangent + binormal)
const D3D10_INPUT_ELEMENT_DESC g_dx10Vert3DLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "COLOR",    0, DXGI_FORMAT_R8G8B8A8_UNORM,  0, 24, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 28, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT,    0, 36, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 44, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 56, D3D10_INPUT_PER_VERTEX_DATA, 0 }
};
const u32 g_dx10Vert3DLayoutCount = sizeof(g_dx10Vert3DLayout) / sizeof(g_dx10Vert3DLayout[0]);

// 20-byte r2dVert_s input layout
const D3D10_INPUT_ELEMENT_DESC g_dx10Vert2DLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D10_INPUT_PER_VERTEX_DATA, 0 }
};
const u32 g_dx10Vert2DLayoutCount = sizeof(g_dx10Vert2DLayout) / sizeof(g_dx10Vert2DLayout[0]);

// 16-byte hashVec3_c shadow-volume input layout matching QioVSInput3D semantics safely within 16-byte stride
const D3D10_INPUT_ELEMENT_DESC g_dx10VertShadowLayout[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "COLOR",    0, DXGI_FORMAT_R8G8B8A8_UNORM,  0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT,    0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 },
	{ "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0 }
};
const u32 g_dx10VertShadowLayoutCount = sizeof(g_dx10VertShadowLayout) / sizeof(g_dx10VertShadowLayout[0]);

struct dx10Texture_s {
	ID3D10Texture2D *tex;
	ID3D10ShaderResourceView *srv;

	dx10Texture_s() : tex(0), srv(0) {}
	~dx10Texture_s() {
		if (srv) { srv->Release(); srv = 0; }
		if (tex) { tex->Release(); tex = 0; }
	}
};

struct dx10DynamicBuffer_s {
	ID3D10Buffer *buf;
	u32 capacity;
	u32 cursor;
	UINT bindFlag;

	dx10DynamicBuffer_s() : buf(0), capacity(0), cursor(0), bindFlag(D3D10_BIND_VERTEX_BUFFER) {}
	~dx10DynamicBuffer_s() { destroy(); }

	void init(UINT inBindFlag) {
		bindFlag = inBindFlag;
	}
	void destroy() {
		if (buf) {
			buf->Release();
			buf = 0;
		}
		capacity = 0;
		cursor = 0;
	}
	ID3D10Buffer *upload(const void *srcData, u32 numBytes, UINT &outOffset) {
		outOffset = 0;
		if (g_d3d10Dev == 0 || srcData == 0 || numBytes == 0) {
			return 0;
		}
		const u32 minRingCap = (bindFlag == D3D10_BIND_INDEX_BUFFER) ? (2u * 1024u * 1024u) : (4u * 1024u * 1024u);
		if (buf == 0 || numBytes > capacity) {
			destroy();
			u32 newCap = (numBytes * 4 > minRingCap) ? (numBytes * 4) : minRingCap;
			newCap = (newCap + 15u) & ~15u;
			D3D10_BUFFER_DESC bd;
			ZeroMemory(&bd, sizeof(bd));
			bd.Usage = D3D10_USAGE_DYNAMIC;
			bd.ByteWidth = newCap;
			bd.BindFlags = bindFlag;
			bd.CPUAccessFlags = D3D10_CPU_ACCESS_WRITE;
			if (FAILED(g_d3d10Dev->CreateBuffer(&bd, 0, &buf)) || buf == 0) {
				return 0;
			}
			capacity = newCap;
			cursor = 0;
		}
		u32 alignedCursor = (cursor + 15u) & ~15u;
		D3D10_MAP mapMode = D3D10_MAP_WRITE_NO_OVERWRITE;
		if (alignedCursor == 0 || alignedCursor + numBytes > capacity) {
			alignedCursor = 0;
			mapMode = D3D10_MAP_WRITE_DISCARD;
		}
		void *mapped = 0;
		if (FAILED(buf->Map(mapMode, 0, &mapped)) || mapped == 0) {
			return 0;
		}
		memcpy((byte *)mapped + alignedCursor, srcData, numBytes);
		buf->Unmap();
		outOffset = (UINT)alignedCursor;
		cursor = alignedCursor + numBytes;
		return buf;
	}
};

struct dx10RenderTarget_s {
	ID3D10Texture2D *colorTex;
	ID3D10RenderTargetView *rtv;
	ID3D10ShaderResourceView *srv;
	ID3D10Texture2D *depthTex;
	ID3D10DepthStencilView *dsv;
	DXGI_FORMAT colorFmt;
	u32 w, h;

	dx10RenderTarget_s() : colorTex(0), rtv(0), srv(0), depthTex(0), dsv(0), colorFmt(DXGI_FORMAT_R8G8B8A8_UNORM), w(0), h(0) {}
	~dx10RenderTarget_s() { destroy(); }

	void destroy() {
		if (dsv)      { dsv->Release();      dsv = 0;      }
		if (depthTex) { depthTex->Release(); depthTex = 0; }
		if (srv)      { srv->Release();      srv = 0;      }
		if (rtv)      { rtv->Release();      rtv = 0;      }
		if (colorTex) { colorTex->Release(); colorTex = 0; }
		w = h = 0;
	}

	bool ensureCreated(u32 newW, u32 newH, DXGI_FORMAT fmt, bool needDepthStencil) {
		if (colorTex && rtv && srv && w == newW && h == newH && colorFmt == fmt) {
			return false;
		}
		destroy();
		if (g_d3d10Dev == 0 || newW == 0 || newH == 0) {
			return true;
		}

		D3D10_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = newW;
		td.Height = newH;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = fmt;
		td.SampleDesc.Count = 1;
		td.SampleDesc.Quality = 0;
		td.Usage = D3D10_USAGE_DEFAULT;
		td.BindFlags = D3D10_BIND_RENDER_TARGET | D3D10_BIND_SHADER_RESOURCE;

		if (FAILED(g_d3d10Dev->CreateTexture2D(&td, 0, &colorTex)) || colorTex == 0) {
			return true;
		}
		if (FAILED(g_d3d10Dev->CreateRenderTargetView(colorTex, 0, &rtv)) || rtv == 0) {
			destroy();
			return true;
		}
		if (FAILED(g_d3d10Dev->CreateShaderResourceView(colorTex, 0, &srv)) || srv == 0) {
			destroy();
			return true;
		}

		if (needDepthStencil) {
			D3D10_TEXTURE2D_DESC dd;
			ZeroMemory(&dd, sizeof(dd));
			dd.Width = newW;
			dd.Height = newH;
			dd.MipLevels = 1;
			dd.ArraySize = 1;
			dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			dd.SampleDesc.Count = 1;
			dd.SampleDesc.Quality = 0;
			dd.Usage = D3D10_USAGE_DEFAULT;
			dd.BindFlags = D3D10_BIND_DEPTH_STENCIL;

			if (FAILED(g_d3d10Dev->CreateTexture2D(&dd, 0, &depthTex)) || depthTex == 0) {
				destroy();
				return true;
			}
			if (FAILED(g_d3d10Dev->CreateDepthStencilView(depthTex, 0, &dsv)) || dsv == 0) {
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

static D3D10_BLEND DX10_MapBlendModeColor(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return D3D10_BLEND_ZERO;
		case BM_ONE:                 return D3D10_BLEND_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return D3D10_BLEND_INV_SRC_COLOR;
		case BM_ONE_MINUS_DST_COLOR: return D3D10_BLEND_INV_DEST_COLOR;
		case BM_ONE_MINUS_SRC_ALPHA: return D3D10_BLEND_INV_SRC_ALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return D3D10_BLEND_INV_DEST_ALPHA;
		case BM_DST_COLOR:           return D3D10_BLEND_DEST_COLOR;
		case BM_DST_ALPHA:           return D3D10_BLEND_DEST_ALPHA;
		case BM_SRC_COLOR:           return D3D10_BLEND_SRC_COLOR;
		case BM_SRC_ALPHA:           return D3D10_BLEND_SRC_ALPHA;
		case BM_SRC_ALPHA_SATURATE:  return D3D10_BLEND_SRC_ALPHA_SAT;
		default:                     return D3D10_BLEND_ONE;
	}
}

static D3D10_BLEND DX10_MapBlendModeAlpha(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return D3D10_BLEND_ZERO;
		case BM_ONE:                 return D3D10_BLEND_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return D3D10_BLEND_INV_SRC_ALPHA;
		case BM_ONE_MINUS_DST_COLOR: return D3D10_BLEND_INV_DEST_ALPHA;
		case BM_ONE_MINUS_SRC_ALPHA: return D3D10_BLEND_INV_SRC_ALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return D3D10_BLEND_INV_DEST_ALPHA;
		case BM_DST_COLOR:           return D3D10_BLEND_DEST_ALPHA;
		case BM_DST_ALPHA:           return D3D10_BLEND_DEST_ALPHA;
		case BM_SRC_COLOR:           return D3D10_BLEND_SRC_ALPHA;
		case BM_SRC_ALPHA:           return D3D10_BLEND_SRC_ALPHA;
		case BM_SRC_ALPHA_SATURATE:  return D3D10_BLEND_ONE;
		default:                     return D3D10_BLEND_ONE;
	}
}

struct dx10RasterKey_s {
	D3D10_FILL_MODE fillMode;
	D3D10_CULL_MODE cullMode;
	INT depthBias;
	float slopeBias;
};

struct dx10RasterEntry_s {
	dx10RasterKey_s key;
	ID3D10RasterizerState *state;
};

struct dx10BlendKey_s {
	BOOL blendEnable;
	D3D10_BLEND srcColor;
	D3D10_BLEND dstColor;
	UINT8 writeMask;
};

struct dx10BlendEntry_s {
	dx10BlendKey_s key;
	ID3D10BlendState *state;
};

struct dx10DepthStencilKey_s {
	BOOL depthEnable;
	BOOL depthWrite;
	D3D10_COMPARISON_FUNC depthFunc;
	BOOL stencilEnable;
	D3D10_COMPARISON_FUNC stencilFunc;
	D3D10_STENCIL_OP stencilZFailOp;
};

struct dx10DepthStencilEntry_s {
	dx10DepthStencilKey_s key;
	ID3D10DepthStencilState *state;
};

class rbDX10_c;

class dx10OcclusionQuery_c : public occlusionQueryAPI_i {
	ID3D10Query *query;
	rbDX10_c *owner;
	bool waiting;
	mutable u32 lastResult;
public:
	dx10OcclusionQuery_c(rbDX10_c *inOwner);
	virtual ~dx10OcclusionQuery_c();
	bool initQuery();
	virtual bool isResultAvailable() const;
	virtual u32 getNumSamplesPassed() const;
	virtual void assignSphereQuery(const vec3_c &center, float radius);
	virtual u32 getPreviousResult() const { return lastResult; }
	virtual u32 waitForLatestResult() const;
};

class rbDX10_c : public rbAPI_i {
	friend class dx10OcclusionQuery_c;

	rbSharedState_c st;
	HWND hWnd;
	u32 winWidth, winHeight;
	bool backendInitialized;
	bool bDrawingShadowVolumes;
	bool stencilTestEnabled;
	bool depthTestEnabled;
	D3D10_COMPARISON_FUNC curDepthFunc;
	D3D10_FILL_MODE curFillMode;
	cullType_e curCullType;
	float curPolyFactor;
	float curPolyUnits;
	blendDef_s curBlend;
	bool curColorMask[4];
	bool curDepthWrite;
	str gpuInfoString;

	IDXGISwapChain *swapChain;
	ID3D10Texture2D *mainBackBufferTex;
	ID3D10RenderTargetView *mainRTV;
	ID3D10Texture2D *mainDepthStencilTex;
	ID3D10DepthStencilView *mainDSV;

	ID3D10Buffer *uniformCB;
	dx10DynamicBuffer_s dynVB;
	dx10DynamicBuffer_s dynIB;
	dx10Texture_s *whiteTex;

	ID3D10SamplerState *sampLinearWrap;
	ID3D10SamplerState *sampLinearClamp;
	ID3D10SamplerState *sampPointClamp;

	arraySTD_c<dx10RasterEntry_s> rasterCache;
	arraySTD_c<dx10BlendEntry_s> blendCache;
	arraySTD_c<dx10DepthStencilEntry_s> dsCache;

	dx10RenderTarget_s sunShadowRT[3];
	dx10RenderTarget_s spotShadowRT;
	dx10RenderTarget_s pointShadowRT[6];
	dx10RenderTarget_s screenRT;
	dx10RenderTarget_s screenRT2;
	dx10RenderTarget_s quarterRT;

	rVertexBuffer_c stageVerts;
	rVertexBuffer_c deformVerts;
	rIndexBuffer_c deformIndices;
	rVertexBuffer_c procVerts;
	rIndexBuffer_c procIndices;
	arraySTD_c<rVert_c> procLines;

public:
	rbDX10_c() {
		hWnd = 0;
		winWidth = 640;
		winHeight = 480;
		backendInitialized = false;
		bDrawingShadowVolumes = false;
		stencilTestEnabled = false;
		depthTestEnabled = true;
		curDepthFunc = D3D10_COMPARISON_LESS_EQUAL;
		curFillMode = D3D10_FILL_SOLID;
		curCullType = CT_TWO_SIDED;
		curPolyFactor = 0.f;
		curPolyUnits = 0.f;
		curColorMask[0] = curColorMask[1] = curColorMask[2] = curColorMask[3] = true;
		curDepthWrite = true;
		swapChain = 0;
		mainBackBufferTex = 0;
		mainRTV = 0;
		mainDepthStencilTex = 0;
		mainDSV = 0;
		uniformCB = 0;
		whiteTex = 0;
		sampLinearWrap = 0;
		sampLinearClamp = 0;
		sampPointClamp = 0;
		dynVB.init(D3D10_BIND_VERTEX_BUFFER);
		dynIB.init(D3D10_BIND_INDEX_BUFFER);
	}

	virtual backEndType_e getType() const {
		return BET_DX10;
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

	dx10Texture_s *createTextureObjectRGBA(const byte *rgba, u32 w, u32 h) {
		if (g_d3d10Dev == 0 || rgba == 0 || w == 0 || h == 0) {
			return 0;
		}
		static arraySTD_c<byte> mipBytes;
		static arraySTD_c<rbMipLevel_s> mipDescs;
		RB_BuildMipChainRGBA(rgba, w, h, mipBytes, mipDescs, false);

		arraySTD_c<D3D10_SUBRESOURCE_DATA> subData;
		subData.resize(mipDescs.size());
		for (u32 i = 0; i < mipDescs.size(); i++) {
			subData[i].pSysMem = mipBytes.getArray() + mipDescs[i].byteOffset;
			subData[i].SysMemPitch = mipDescs[i].width * 4;
			subData[i].SysMemSlicePitch = mipDescs[i].byteSize;
		}

		D3D10_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = w;
		td.Height = h;
		td.MipLevels = mipDescs.size();
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.SampleDesc.Quality = 0;
		td.Usage = D3D10_USAGE_DEFAULT;
		td.BindFlags = D3D10_BIND_SHADER_RESOURCE;

		dx10Texture_s *obj = new dx10Texture_s();
		if (FAILED(g_d3d10Dev->CreateTexture2D(&td, subData.getArray(), &obj->tex)) || obj->tex == 0) {
			delete obj;
			return 0;
		}
		D3D10_SHADER_RESOURCE_VIEW_DESC sd;
		ZeroMemory(&sd, sizeof(sd));
		sd.Format = td.Format;
		sd.ViewDimension = D3D10_SRV_DIMENSION_TEXTURE2D;
		sd.Texture2D.MostDetailedMip = 0;
		sd.Texture2D.MipLevels = td.MipLevels;
		if (FAILED(g_d3d10Dev->CreateShaderResourceView(obj->tex, &sd, &obj->srv)) || obj->srv == 0) {
			delete obj;
			return 0;
		}
		return obj;
	}

	bool createStaticResources() {
		// 1x1 white fallback texture
		const byte whitePixel[4] = { 255, 255, 255, 255 };
		whiteTex = createTextureObjectRGBA(whitePixel, 1, 1);
		if (whiteTex == 0) {
			return true;
		}

		// Constant buffer matching rbUniformBuffer_s (960 bytes)
		D3D10_BUFFER_DESC cbd;
		ZeroMemory(&cbd, sizeof(cbd));
		cbd.Usage = D3D10_USAGE_DYNAMIC;
		cbd.ByteWidth = sizeof(rbUniformBuffer_s);
		cbd.BindFlags = D3D10_BIND_CONSTANT_BUFFER;
		cbd.CPUAccessFlags = D3D10_CPU_ACCESS_WRITE;
		if (FAILED(g_d3d10Dev->CreateBuffer(&cbd, 0, &uniformCB)) || uniformCB == 0) {
			return true;
		}

		// Samplers: s0/s1 wrap or clamp linear, s2 clamp linear
		D3D10_SAMPLER_DESC sd;
		ZeroMemory(&sd, sizeof(sd));
		sd.Filter = D3D10_FILTER_MIN_MAG_MIP_LINEAR;
		sd.AddressU = D3D10_TEXTURE_ADDRESS_WRAP;
		sd.AddressV = D3D10_TEXTURE_ADDRESS_WRAP;
		sd.AddressW = D3D10_TEXTURE_ADDRESS_WRAP;
		sd.MipLODBias = 0.f;
		sd.MaxAnisotropy = 1;
		sd.ComparisonFunc = D3D10_COMPARISON_ALWAYS;
		sd.MinLOD = 0.f;
		sd.MaxLOD = D3D10_FLOAT32_MAX;
		if (FAILED(g_d3d10Dev->CreateSamplerState(&sd, &sampLinearWrap))) return true;

		sd.AddressU = D3D10_TEXTURE_ADDRESS_CLAMP;
		sd.AddressV = D3D10_TEXTURE_ADDRESS_CLAMP;
		sd.AddressW = D3D10_TEXTURE_ADDRESS_CLAMP;
		if (FAILED(g_d3d10Dev->CreateSamplerState(&sd, &sampLinearClamp))) return true;

		sd.Filter = D3D10_FILTER_MIN_MAG_MIP_POINT;
		if (FAILED(g_d3d10Dev->CreateSamplerState(&sd, &sampPointClamp))) return true;

		return false;
	}

	void unbindAllSRVs() {
		if (g_d3d10Dev == 0) return;
		ID3D10ShaderResourceView *nullSRVs[RB_NUM_TEXSLOTS];
		memset(nullSRVs, 0, sizeof(nullSRVs));
		g_d3d10Dev->PSSetShaderResources(0, RB_NUM_TEXSLOTS, nullSRVs);
	}

	void uploadUniforms(const rbUniformBuffer_s &inU, const rbShaderPermutation_s &perm) {
		if (uniformCB == 0 || g_d3d10Dev == 0) return;
		void *mapped = 0;
		if (SUCCEEDED(uniformCB->Map(D3D10_MAP_WRITE_DISCARD, 0, &mapped)) && mapped) {
			rbUniformBuffer_s *dst = (rbUniformBuffer_s *)mapped;
			memcpy(dst, &inU, sizeof(rbUniformBuffer_s));
			dst->permFlags[0] = perm.flags;
			dst->permFlags[1] = (u32)perm.reliefMappingMode;
			dst->permFlags[2] = (u32)perm.cubeMapMode;
			dst->permFlags[3] = (u32)perm.postProcessMode;
			uniformCB->Unmap();
		}
		g_d3d10Dev->VSSetConstantBuffers(0, 1, &uniformCB);
		g_d3d10Dev->PSSetConstantBuffers(0, 1, &uniformCB);
	}

	void applyViewport(u32 w, u32 h, float minZ, float maxZ) {
		if (g_d3d10Dev == 0) return;
		D3D10_VIEWPORT vp;
		vp.TopLeftX = 0;
		vp.TopLeftY = 0;
		vp.Width = w ? w : 1;
		vp.Height = h ? h : 1;
		vp.MinDepth = minZ;
		vp.MaxDepth = maxZ;
		g_d3d10Dev->RSSetViewports(1, &vp);
	}

	void applyRasterizerState(D3D10_FILL_MODE fillMode, cullType_e ct, float polyFactor, float polyUnits) {
		if (g_d3d10Dev == 0) return;
		curFillMode = fillMode;
		curCullType = ct;
		curPolyFactor = polyFactor;
		curPolyUnits = polyUnits;

		D3D10_CULL_MODE d3dCull = D3D10_CULL_FRONT;
		if (ct == CT_TWO_SIDED) {
			d3dCull = D3D10_CULL_NONE;
		} else if (ct == CT_BACK_SIDED) {
			d3dCull = D3D10_CULL_BACK;
		} else {
			d3dCull = D3D10_CULL_FRONT;
		}

		dx10RasterKey_s key;
		key.fillMode = fillMode;
		key.cullMode = d3dCull;
		key.depthBias = (INT)polyUnits;
		key.slopeBias = polyFactor;

		for (u32 i = 0; i < rasterCache.size(); i++) {
			const dx10RasterKey_s &k = rasterCache[i].key;
			if (k.fillMode == key.fillMode && k.cullMode == key.cullMode &&
				k.depthBias == key.depthBias && k.slopeBias == key.slopeBias) {
				g_d3d10Dev->RSSetState(rasterCache[i].state);
				return;
			}
		}

		D3D10_RASTERIZER_DESC rd;
		ZeroMemory(&rd, sizeof(rd));
		rd.FillMode = key.fillMode;
		rd.CullMode = key.cullMode;
		rd.FrontCounterClockwise = TRUE;
		rd.DepthBias = key.depthBias;
		rd.DepthBiasClamp = 0.f;
		rd.SlopeScaledDepthBias = key.slopeBias;
		rd.DepthClipEnable = TRUE;
		rd.ScissorEnable = FALSE;
		rd.MultisampleEnable = FALSE;
		rd.AntialiasedLineEnable = FALSE;

		ID3D10RasterizerState *rs = 0;
		if (SUCCEEDED(g_d3d10Dev->CreateRasterizerState(&rd, &rs)) && rs) {
			dx10RasterEntry_s e;
			e.key = key;
			e.state = rs;
			rasterCache.push_back(e);
			g_d3d10Dev->RSSetState(rs);
		}
	}

	void applyBlendAndColorMask(const blendDef_s &bd, const bool mask[4]) {
		if (g_d3d10Dev == 0) return;
		curBlend = bd;
		for (u32 i = 0; i < 4; i++) curColorMask[i] = mask[i];

		UINT8 wmask = 0;
		if (mask[0]) wmask |= D3D10_COLOR_WRITE_ENABLE_RED;
		if (mask[1]) wmask |= D3D10_COLOR_WRITE_ENABLE_GREEN;
		if (mask[2]) wmask |= D3D10_COLOR_WRITE_ENABLE_BLUE;
		if (mask[3]) wmask |= D3D10_COLOR_WRITE_ENABLE_ALPHA;

		dx10BlendKey_s key;
		key.blendEnable = bd.isNonZero() ? TRUE : FALSE;
		key.srcColor = key.blendEnable ? DX10_MapBlendModeColor(bd.src) : D3D10_BLEND_ONE;
		key.dstColor = key.blendEnable ? DX10_MapBlendModeColor(bd.dst) : D3D10_BLEND_ZERO;
		key.writeMask = wmask;

		const float blendFactor[4] = { 0.f, 0.f, 0.f, 0.f };
		for (u32 i = 0; i < blendCache.size(); i++) {
			const dx10BlendKey_s &k = blendCache[i].key;
			if (k.blendEnable == key.blendEnable && k.srcColor == key.srcColor &&
				k.dstColor == key.dstColor && k.writeMask == key.writeMask) {
				g_d3d10Dev->OMSetBlendState(blendCache[i].state, blendFactor, 0xffffffffu);
				return;
			}
		}

		D3D10_BLEND_DESC desc;
		ZeroMemory(&desc, sizeof(desc));
		desc.AlphaToCoverageEnable = FALSE;
		desc.BlendEnable[0] = key.blendEnable;
		desc.SrcBlend = key.srcColor;
		desc.DestBlend = key.dstColor;
		desc.BlendOp = D3D10_BLEND_OP_ADD;
		desc.SrcBlendAlpha = key.blendEnable ? DX10_MapBlendModeAlpha(bd.src) : D3D10_BLEND_ONE;
		desc.DestBlendAlpha = key.blendEnable ? DX10_MapBlendModeAlpha(bd.dst) : D3D10_BLEND_ZERO;
		desc.BlendOpAlpha = D3D10_BLEND_OP_ADD;
		for (u32 rt = 0; rt < 8; rt++) {
			desc.RenderTargetWriteMask[rt] = key.writeMask;
		}

		ID3D10BlendState *bs = 0;
		if (SUCCEEDED(g_d3d10Dev->CreateBlendState(&desc, &bs)) && bs) {
			dx10BlendEntry_s e;
			e.key = key;
			e.state = bs;
			blendCache.push_back(e);
			g_d3d10Dev->OMSetBlendState(bs, blendFactor, 0xffffffffu);
		}
	}

	void applyDepthStencilState(bool depthEnable, bool depthWrite, D3D10_COMPARISON_FUNC depthFunc,
		bool stencilEnable, D3D10_COMPARISON_FUNC stencilFunc, D3D10_STENCIL_OP stencilZFailOp)
	{
		if (g_d3d10Dev == 0) return;
		depthTestEnabled = depthEnable;
		curDepthWrite = depthWrite;
		curDepthFunc = depthFunc;
		stencilTestEnabled = stencilEnable;

		dx10DepthStencilKey_s key;
		key.depthEnable = depthEnable ? TRUE : FALSE;
		key.depthWrite = depthWrite ? TRUE : FALSE;
		key.depthFunc = depthFunc;
		key.stencilEnable = stencilEnable ? TRUE : FALSE;
		key.stencilFunc = stencilFunc;
		key.stencilZFailOp = stencilZFailOp;

		for (u32 i = 0; i < dsCache.size(); i++) {
			const dx10DepthStencilKey_s &k = dsCache[i].key;
			if (k.depthEnable == key.depthEnable && k.depthWrite == key.depthWrite &&
				k.depthFunc == key.depthFunc && k.stencilEnable == key.stencilEnable &&
				k.stencilFunc == key.stencilFunc && k.stencilZFailOp == key.stencilZFailOp) {
				g_d3d10Dev->OMSetDepthStencilState(dsCache[i].state, 0);
				return;
			}
		}

		D3D10_DEPTH_STENCIL_DESC dd;
		ZeroMemory(&dd, sizeof(dd));
		dd.DepthEnable = key.depthEnable;
		dd.DepthWriteMask = key.depthWrite ? D3D10_DEPTH_WRITE_MASK_ALL : D3D10_DEPTH_WRITE_MASK_ZERO;
		dd.DepthFunc = key.depthFunc;
		dd.StencilEnable = key.stencilEnable;
		dd.StencilReadMask = 0xFF;
		dd.StencilWriteMask = 0xFF;
		dd.FrontFace.StencilFailOp = D3D10_STENCIL_OP_KEEP;
		dd.FrontFace.StencilDepthFailOp = key.stencilZFailOp;
		dd.FrontFace.StencilPassOp = D3D10_STENCIL_OP_KEEP;
		dd.FrontFace.StencilFunc = key.stencilFunc;
		dd.BackFace = dd.FrontFace;

		ID3D10DepthStencilState *dss = 0;
		if (SUCCEEDED(g_d3d10Dev->CreateDepthStencilState(&dd, &dss)) && dss) {
			dx10DepthStencilEntry_s e;
			e.key = key;
			e.state = dss;
			dsCache.push_back(e);
			g_d3d10Dev->OMSetDepthStencilState(dss, 0);
		}
	}

	ID3D10ShaderResourceView *resolveTexSRV(textureAPI_i *tex, bool fallbackWhite) const {
		dx10Texture_s *h = tex ? (dx10Texture_s *)tex->getInternalHandleV() : 0;
		if (h && h->srv) {
			return h->srv;
		}
		return (fallbackWhite && whiteTex) ? whiteTex->srv : 0;
	}

	bool bindStageAndShader(const rbEvaluatedStage_s &desc) {
		dx10Shader_c *sh = DX10_RegisterShader(desc.perm);
		if (sh == 0 || !sh->isValid()) {
			return true;
		}
		if (desc.disableStencilTest && stencilTestEnabled) {
			stencilTestEnabled = false;
		}

		applyViewport(st.viewPortWidth, st.viewPortHeight, desc.minDepth, desc.maxDepth);
		applyRasterizerState(curFillMode, desc.cullType, desc.polygonOffsetFactor, desc.polygonOffsetUnits);
		applyBlendAndColorMask(desc.blend, desc.colorMask);
		applyDepthStencilState(
			!st.is2D,
			!st.is2D && desc.depthWrite,
			D3D10_COMPARISON_LESS_EQUAL,
			stencilTestEnabled,
			D3D10_COMPARISON_EQUAL,
			D3D10_STENCIL_OP_KEEP);

		ID3D10ShaderResourceView *srvs[RB_NUM_TEXSLOTS];
		memset(srvs, 0, sizeof(srvs));
		srvs[RB_TEXSLOT_COLORMAP]    = resolveTexSRV(desc.textures[RB_TEXSLOT_COLORMAP], true);
		srvs[RB_TEXSLOT_LIGHTMAP]    = resolveTexSRV(desc.textures[RB_TEXSLOT_LIGHTMAP], false);
		srvs[RB_TEXSLOT_BUMPMAP]     = resolveTexSRV(desc.textures[RB_TEXSLOT_BUMPMAP], false);
		srvs[RB_TEXSLOT_HEIGHTMAP]   = resolveTexSRV(desc.textures[RB_TEXSLOT_HEIGHTMAP], false);
		srvs[RB_TEXSLOT_DELUXEMAP]   = resolveTexSRV(desc.textures[RB_TEXSLOT_DELUXEMAP], false);
		srvs[RB_TEXSLOT_SPECULARMAP] = resolveTexSRV(desc.textures[RB_TEXSLOT_SPECULARMAP], false);

		dx10Texture_s *cubeH = desc.cubeMap ? (dx10Texture_s *)desc.cubeMap->getInternalHandleV() : 0;
		srvs[RB_TEXSLOT_CUBEMAP] = (cubeH && cubeH->srv) ? cubeH->srv : 0;

		if (!st.bDrawingSunShadowMapPass && st.curCubeMapSide < 0 && st.r_shadows == 2) {
			if (st.curLight) {
				if (st.curLight->isSpotLight()) {
					srvs[RB_TEXSLOT_SHADOW0] = spotShadowRT.srv ? spotShadowRT.srv : (whiteTex ? whiteTex->srv : 0);
				} else {
					for (u32 s = 0; s < 6; s++) {
						srvs[RB_TEXSLOT_SHADOW0 + s] = pointShadowRT[s].srv ? pointShadowRT[s].srv : (whiteTex ? whiteTex->srv : 0);
					}
				}
			} else if (st.bHasSunLight) {
				for (u32 l = 0; l < 3; l++) {
					srvs[RB_TEXSLOT_SHADOW0 + l] = sunShadowRT[l].srv ? sunShadowRT[l].srv : (whiteTex ? whiteTex->srv : 0);
				}
			}
		}

		g_d3d10Dev->PSSetShaderResources(0, RB_NUM_TEXSLOTS, srvs);

		textureAPI_i *t0 = desc.textures[RB_TEXSLOT_COLORMAP];
		textureAPI_i *t1 = desc.textures[RB_TEXSLOT_LIGHTMAP];
		const bool clamp0 = t0 && (t0->getWrapMode() == TWM_CLAMP || t0->getWrapMode() == TWM_CLAMP_TO_EDGE);
		const bool clamp1 = t1 && (t1->getWrapMode() == TWM_CLAMP || t1->getWrapMode() == TWM_CLAMP_TO_EDGE);
		ID3D10SamplerState *samps[3] = {
			clamp0 ? sampLinearClamp : sampLinearWrap,
			clamp1 ? sampLinearClamp : sampLinearWrap,
			sampLinearClamp
		};
		g_d3d10Dev->PSSetSamplers(0, 3, samps);

		g_d3d10Dev->IASetInputLayout(desc.perm.shaderType == RB_SHADER_2D ? sh->layout2D : sh->layout3D);
		g_d3d10Dev->VSSetShader(sh->vs);
		g_d3d10Dev->PSSetShader(sh->ps);
		uploadUniforms(desc.uniforms, desc.perm);
		return false;
	}

	void drawIndexed3DBuffers(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (rb_ignoreDrawCalls3D.getInt() || verts.size() == 0 || indices.getNumIndices() == 0) {
			return;
		}
		ID3D10Buffer *vb = (ID3D10Buffer *)verts.getInternalHandleVoid();
		ID3D10Buffer *ib = (ID3D10Buffer *)indices.getInternalHandleVoid();
		const bool usedGPU = (vb != 0 && ib != 0);

		UINT vbOffset = 0;
		UINT ibOffset = 0;
		if (vb == 0) {
			vb = dynVB.upload(verts.getArray(), verts.getSizeInBytes(), vbOffset);
		}
		if (ib == 0) {
			ib = dynIB.upload(indices.getArray(), indices.getSizeInBytes(), ibOffset);
		}
		if (vb == 0 || ib == 0) {
			return;
		}

		UINT stride = sizeof(rVert_c);
		g_d3d10Dev->IASetVertexBuffers(0, 1, &vb, &stride, &vbOffset);
		g_d3d10Dev->IASetIndexBuffer(ib, indices.is32Bit() ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, ibOffset);
		g_d3d10Dev->IASetPrimitiveTopology(D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		g_d3d10Dev->DrawIndexed(indices.getNumIndices(), 0, 0);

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
		if (g_d3d10Dev == 0 || lineVerts == 0 || numVerts < 2) return;
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (rgba) {
			desc.uniforms.materialColor[0] = rgba[0];
			desc.uniforms.materialColor[1] = rgba[1];
			desc.uniforms.materialColor[2] = rgba[2];
			desc.uniforms.materialColor[3] = 1.f;
		}
		if (bindStageAndShader(desc)) return;
		UINT vbOffset = 0;
		ID3D10Buffer *vb = dynVB.upload(lineVerts, numVerts * sizeof(rVert_c), vbOffset);
		if (vb == 0) return;
		UINT stride = sizeof(rVert_c);
		g_d3d10Dev->IASetVertexBuffers(0, 1, &vb, &stride, &vbOffset);
		g_d3d10Dev->IASetPrimitiveTopology(D3D10_PRIMITIVE_TOPOLOGY_LINELIST);
		g_d3d10Dev->Draw(numVerts, 0);
	}

	void stopDrawingShadowVolumes() {
		if (!bDrawingShadowVolumes) return;
		curFillMode = D3D10_FILL_SOLID;
		applyRasterizerState(D3D10_FILL_SOLID, CT_FRONT_SIDED, 0.f, 0.f);
		bool allColor[4] = { true, true, true, true };
		blendDef_s noBlend;
		applyBlendAndColorMask(noBlend, allColor);
		applyDepthStencilState(true, false, D3D10_COMPARISON_LESS_EQUAL, true, D3D10_COMPARISON_EQUAL, D3D10_STENCIL_OP_KEEP);
		bDrawingShadowVolumes = false;
	}

	bool shouldUseScreenRT() const {
		return rb_forceBlur.getInt() != 0 || rb_forceBloom.getInt() != 0;
	}

	ID3D10DepthStencilView *getActiveDSV() const {
		if (shouldUseScreenRT() && screenRT.dsv) {
			return screenRT.dsv;
		}
		return mainDSV;
	}

	void bindActiveMainTarget() {
		unbindAllSRVs();
		if (shouldUseScreenRT() && !screenRT.ensureCreated(winWidth, winHeight, DXGI_FORMAT_R8G8B8A8_UNORM, true)) {
			g_d3d10Dev->OMSetRenderTargets(1, &screenRT.rtv, screenRT.dsv);
		} else {
			g_d3d10Dev->OMSetRenderTargets(1, &mainRTV, mainDSV);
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
		if (g_d3d10Dev) {
			blendDef_s noBlend;
			applyBlendAndColorMask(noBlend, curColorMask);
			applyRasterizerState(curFillMode, curCullType, 0.f, 0.f);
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
		if (g_d3d10Dev) {
			blendDef_s bd;
			bd.src = BM_ONE;
			bd.dst = BM_ONE;
			applyBlendAndColorMask(bd, curColorMask);
		}
	}
	virtual void setViewPort(u32 newWidth, u32 newHeight) {
		st.setViewPortSize(newWidth, newHeight);
		applyViewport(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
	}

	virtual void setCurLight(const rLightAPI_i *light) {
		if (st.curLight == light) return;
		st.curLight = light;
		if (g_d3d10Dev) {
			ID3D10DepthStencilView *dsv = getActiveDSV();
			if (dsv) {
				g_d3d10Dev->ClearDepthStencilView(dsv, D3D10_CLEAR_STENCIL, 1.f, 0);
			}
		}
	}

	virtual void setBDrawingSunShadowMapPass(bool bNewDrawingSunShadowMapPass, int newSunShadowMapLOD) {
		if (g_d3d10Dev == 0) return;
		if (st.bDrawingSunShadowMapPass == bNewDrawingSunShadowMapPass && st.shadowMapLOD == newSunShadowMapLOD) {
			return;
		}
		if (bNewDrawingSunShadowMapPass) {
			u32 smSize = 1024;
			if (rb_forceSunShadowMapSize.getInt() > 0) {
				smSize = (u32)rb_forceSunShadowMapSize.getInt();
			}
			int lod = (newSunShadowMapLOD < 0) ? 0 : ((newSunShadowMapLOD > 2) ? 2 : newSunShadowMapLOD);
			unbindAllSRVs();
			if (!sunShadowRT[lod].ensureCreated(smSize, smSize, DXGI_FORMAT_R32_FLOAT, true)) {
				g_d3d10Dev->OMSetRenderTargets(1, &sunShadowRT[lod].rtv, sunShadowRT[lod].dsv);
				applyViewport(smSize, smSize, 0.f, 1.f);
				const float clearWhite[4] = { 1.f, 1.f, 1.f, 1.f };
				g_d3d10Dev->ClearRenderTargetView(sunShadowRT[lod].rtv, clearWhite);
				g_d3d10Dev->ClearDepthStencilView(sunShadowRT[lod].dsv, D3D10_CLEAR_DEPTH, 1.f, 0);
			}
			st.beginSunShadowPass(lod, smSize);
		} else {
			bindActiveMainTarget();
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			applyViewport(winWidth, winHeight, 0.f, 1.f);
		}
	}

	virtual void setCurrentDrawCallCubeMapSide(int iCubeSide) {
		if (g_d3d10Dev == 0 || iCubeSide == st.curCubeMapSide) return;
		if (iCubeSide == -1) {
			bindActiveMainTarget();
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			applyViewport(winWidth, winHeight, 0.f, 1.f);
			return;
		}
		unbindAllSRVs();
		dx10RenderTarget_s *target = (st.curLight && st.curLight->isSpotLight()) ? &spotShadowRT : &pointShadowRT[iCubeSide];
		if (!target->ensureCreated(st.curShadowMapW, st.curShadowMapH, DXGI_FORMAT_R32_FLOAT, true)) {
			g_d3d10Dev->OMSetRenderTargets(1, &target->rtv, target->dsv);
			applyViewport(st.curShadowMapW, st.curShadowMapH, 0.f, 1.f);
			const float clearWhite[4] = { 1.f, 1.f, 1.f, 1.f };
			g_d3d10Dev->ClearRenderTargetView(target->rtv, clearWhite);
			g_d3d10Dev->ClearDepthStencilView(target->dsv, D3D10_CLEAR_DEPTH, 1.f, 0);
		}
		st.beginPointOrSpotShadowPass(iCubeSide);
	}

	virtual void beginFrame() {
		if (g_d3d10Dev == 0) return;
		bindActiveMainTarget();
		applyViewport(winWidth, winHeight, 0.f, 1.f);
		const float clearBlack[4] = { 0.f, 0.f, 0.f, 0.f };
		if (shouldUseScreenRT() && screenRT.rtv && screenRT.dsv) {
			g_d3d10Dev->ClearRenderTargetView(screenRT.rtv, clearBlack);
			g_d3d10Dev->ClearDepthStencilView(screenRT.dsv, D3D10_CLEAR_DEPTH | D3D10_CLEAR_STENCIL, 1.f, 0);
		} else if (mainRTV && mainDSV) {
			g_d3d10Dev->ClearRenderTargetView(mainRTV, clearBlack);
			g_d3d10Dev->ClearDepthStencilView(mainDSV, D3D10_CLEAR_DEPTH | D3D10_CLEAR_STENCIL, 1.f, 0);
		}
		st.beginFrame(g_ms);
	}

	virtual void endFrame() {
		if (g_d3d10Dev == 0) return;
		stopDrawingShadowVolumes();
		if (swapChain) {
			swapChain->Present(0, 0);
		}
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
		if (g_d3d10Dev == 0) return;
		ID3D10DepthStencilView *dsv = getActiveDSV();
		if (dsv) {
			g_d3d10Dev->ClearDepthStencilView(dsv, D3D10_CLEAR_DEPTH, 1.f, 0);
		}
	}

	void drawPostProcessQuad(ID3D10ShaderResourceView *src0, ID3D10ShaderResourceView *src1, s32 postMode, u32 targetW, u32 targetH) {
		rbShaderPermutation_s perm;
		perm.shaderType = RB_SHADER_2D;
		perm.postProcessMode = postMode;
		dx10Shader_c *sh = DX10_RegisterShader(perm);
		if (sh == 0 || !sh->isValid() || sh->layout2D == 0) return;

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		applyViewport(targetW, targetH, 0.f, 1.f);
		applyRasterizerState(D3D10_FILL_SOLID, CT_TWO_SIDED, 0.f, 0.f);
		blendDef_s noBlend;
		bool allMask[4] = { true, true, true, true };
		applyBlendAndColorMask(noBlend, allMask);
		applyDepthStencilState(false, false, D3D10_COMPARISON_ALWAYS, false, D3D10_COMPARISON_ALWAYS, D3D10_STENCIL_OP_KEEP);

		ID3D10ShaderResourceView *srvs[2] = { src0, src1 };
		g_d3d10Dev->PSSetShaderResources(0, 2, srvs);
		ID3D10SamplerState *samps[3] = { sampLinearClamp, sampLinearClamp, sampLinearClamp };
		g_d3d10Dev->PSSetSamplers(0, 3, samps);

		g_d3d10Dev->IASetInputLayout(sh->layout2D);
		g_d3d10Dev->VSSetShader(sh->vs);
		g_d3d10Dev->PSSetShader(sh->ps);
		uploadUniforms(u, perm);

		r2dVert_s quad[4];
		u16 idx[6];
		RB_BuildFullScreenQuad2D((float)winWidth, (float)winHeight, false, quad, idx);
		UINT vbOffset = 0;
		UINT ibOffset = 0;
		ID3D10Buffer *vb = dynVB.upload(quad, sizeof(quad), vbOffset);
		ID3D10Buffer *ib = dynIB.upload(idx, sizeof(idx), ibOffset);
		if (vb && ib) {
			UINT stride = sizeof(r2dVert_s);
			g_d3d10Dev->IASetVertexBuffers(0, 1, &vb, &stride, &vbOffset);
			g_d3d10Dev->IASetIndexBuffer(ib, DXGI_FORMAT_R16_UINT, ibOffset);
			g_d3d10Dev->IASetPrimitiveTopology(D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			g_d3d10Dev->DrawIndexed(6, 0, 0);
		}
		ID3D10ShaderResourceView *nullTwo[2] = { 0, 0 };
		g_d3d10Dev->PSSetShaderResources(0, 2, nullTwo);
	}

	virtual void setup2DView() {
		if (g_d3d10Dev == 0) return;
		stopDrawingShadowVolumes();
		stencilTestEnabled = false;
		st.setup2DView(winWidth, winHeight);

		if (shouldUseScreenRT() && screenRT.srv) {
			unbindAllSRVs();
			screenRT2.ensureCreated(winWidth, winHeight, DXGI_FORMAT_R8G8B8A8_UNORM, false);
			if (rb_forceBloom.getInt() == 0) {
				g_d3d10Dev->OMSetRenderTargets(1, &screenRT2.rtv, 0);
				drawPostProcessQuad(screenRT.srv, 0, RBPOST_BLUR_H, winWidth, winHeight);

				g_d3d10Dev->OMSetRenderTargets(1, &mainRTV, mainDSV);
				drawPostProcessQuad(screenRT2.srv, 0, RBPOST_BLUR_V, winWidth, winHeight);
			} else {
				const u32 qw = (winWidth > 4) ? (winWidth / 4) : 1;
				const u32 qh = (winHeight > 4) ? (winHeight / 4) : 1;
				quarterRT.ensureCreated(qw, qh, DXGI_FORMAT_R8G8B8A8_UNORM, false);

				g_d3d10Dev->OMSetRenderTargets(1, &quarterRT.rtv, 0);
				drawPostProcessQuad(screenRT.srv, 0, RBPOST_NONE, qw, qh);

				g_d3d10Dev->OMSetRenderTargets(1, &screenRT2.rtv, 0);
				drawPostProcessQuad(screenRT.srv, quarterRT.srv, RBPOST_BLOOM, winWidth, winHeight);

				g_d3d10Dev->OMSetRenderTargets(1, &screenRT.rtv, 0);
				drawPostProcessQuad(screenRT2.srv, 0, RBPOST_BLUR_H, winWidth, winHeight);

				g_d3d10Dev->OMSetRenderTargets(1, &mainRTV, mainDSV);
				drawPostProcessQuad(screenRT.srv, 0, RBPOST_BLUR_V, winWidth, winHeight);
			}
		}

		applyViewport(winWidth, winHeight, 0.f, 1.f);
		applyRasterizerState(D3D10_FILL_SOLID, CT_TWO_SIDED, 0.f, 0.f);
		applyDepthStencilState(false, false, D3D10_COMPARISON_ALWAYS, false, D3D10_COMPARISON_ALWAYS, D3D10_STENCIL_OP_KEEP);
	}

	virtual void setup3DView(const vec3_c &newCamPos, const axis_c &camAxis) {
		st.setup3DView(newCamPos, camAxis);
		if (g_d3d10Dev) {
			applyDepthStencilState(true, true, D3D10_COMPARISON_LESS_EQUAL, stencilTestEnabled, D3D10_COMPARISON_EQUAL, D3D10_STENCIL_OP_KEEP);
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
		if (g_d3d10Dev == 0 || verts == 0 || indices == 0 || numVerts == 0 || numIndices < 3) return;
		stopDrawingShadowVolumes();

		UINT vbOffset = 0;
		UINT ibOffset = 0;
		ID3D10Buffer *vb = dynVB.upload(verts, numVerts * sizeof(r2dVert_s), vbOffset);
		ID3D10Buffer *ib = dynIB.upload(indices, numIndices * sizeof(u16), ibOffset);
		if (vb == 0 || ib == 0) return;

		UINT stride = sizeof(r2dVert_s);
		g_d3d10Dev->IASetVertexBuffers(0, 1, &vb, &stride, &vbOffset);
		g_d3d10Dev->IASetIndexBuffer(ib, DXGI_FORMAT_R16_UINT, ibOffset);
		g_d3d10Dev->IASetPrimitiveTopology(D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		u32 numStages = (st.lastMat && st.lastMat->getNumStages() > 0) ? st.lastMat->getNumStages() : 1;
		for (u32 i = 0; i < numStages; i++) {
			rbEvaluatedStage_s desc;
			RB_Evaluate2DStage(st, i, desc);
			if (desc.skipStage) continue;
			if (bindStageAndShader(desc)) continue;
			g_d3d10Dev->DrawIndexed(numIndices, 0, 0);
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
		curFillMode = D3D10_FILL_WIREFRAME;
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(verts, indices);
		}
		curFillMode = D3D10_FILL_SOLID;
		applyRasterizerState(D3D10_FILL_SOLID, desc.cullType, 0.f, 0.f);
		applyViewport(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
		stencilTestEnabled = savedStencil;
	}

	virtual void drawElements(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (g_d3d10Dev == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;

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
		if (g_d3d10Dev == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		drawWireframeOverlay(verts, indices, false);
	}

	virtual void drawElementsWithSingleTexture(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, textureAPI_i *tex) {
		if (g_d3d10Dev == 0 || tex == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		stopDrawingShadowVolumes();
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, tex, RB_SHADER_GENERIC, desc);
		if (!bindStageAndShader(desc)) {
			drawIndexed3DBuffers(verts, indices);
		}
	}

	virtual void drawIndexedShadowVolume(const rPointBuffer_c *points, const rIndexBuffer_c *indices) {
		if (g_d3d10Dev == 0 || points == 0 || indices == 0 || points->size() == 0 || indices->getNumIndices() == 0) return;

		rbShaderPermutation_s perm;
		perm.shaderType = RB_SHADER_DEPTH_PASS;
		dx10Shader_c *sh = DX10_RegisterShader(perm);
		if (sh == 0 || !sh->isValid() || sh->layoutShadow == 0) return;

		UINT vbOffset = 0;
		UINT ibOffset = 0;
		ID3D10Buffer *vb = dynVB.upload(points->getArray(), points->getSizeInBytes(), vbOffset);
		ID3D10Buffer *ib = dynIB.upload(indices->getArray(), indices->getSizeInBytes(), ibOffset);
		if (vb == 0 || ib == 0) return;

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		u.materialColor[0] = 1.f;
		u.materialColor[1] = 1.f;
		u.materialColor[2] = 0.f;
		u.materialColor[3] = 0.5f;

		g_d3d10Dev->IASetInputLayout(sh->layoutShadow);
		g_d3d10Dev->VSSetShader(sh->vs);
		g_d3d10Dev->PSSetShader(sh->ps);
		uploadUniforms(u, perm);

		UINT stride = sizeof(hashVec3_c);
		g_d3d10Dev->IASetVertexBuffers(0, 1, &vb, &stride, &vbOffset);
		g_d3d10Dev->IASetIndexBuffer(ib, indices->is32Bit() ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, ibOffset);
		g_d3d10Dev->IASetPrimitiveTopology(D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		if (rb_showShadowVolumes.getInt()) {
			blendDef_s bd; bd.src = BM_ONE; bd.dst = BM_ONE;
			bool allColor[4] = { true, true, true, true };
			applyBlendAndColorMask(bd, allColor);
			applyDepthStencilState(true, false, D3D10_COMPARISON_LESS_EQUAL, false, D3D10_COMPARISON_ALWAYS, D3D10_STENCIL_OP_KEEP);
			D3D10_FILL_MODE fm = (rb_showShadowVolumes.getInt() == 2) ? D3D10_FILL_WIREFRAME : D3D10_FILL_SOLID;
			applyRasterizerState(fm, st.resolveCullType(CT_FRONT_SIDED, false), 0.f, 0.f);
			g_d3d10Dev->DrawIndexed(indices->getNumIndices(), 0, 0);
			applyRasterizerState(D3D10_FILL_SOLID, CT_FRONT_SIDED, 0.f, 0.f);
			return;
		}

		if (!bDrawingShadowVolumes) {
			blendDef_s noBlend;
			bool noColor[4] = { false, false, false, false };
			applyBlendAndColorMask(noBlend, noColor);
			stencilTestEnabled = true;
			bDrawingShadowVolumes = true;
		}

		// Two-pass depth-fail shadow volume matching gl_main.cpp and backEndDX9
		applyRasterizerState(D3D10_FILL_SOLID, st.resolveCullType(CT_BACK_SIDED, false), 0.f, 0.f);
		applyDepthStencilState(true, false, D3D10_COMPARISON_LESS, true, D3D10_COMPARISON_ALWAYS, D3D10_STENCIL_OP_INCR);
		g_d3d10Dev->DrawIndexed(indices->getNumIndices(), 0, 0);

		applyRasterizerState(D3D10_FILL_SOLID, st.resolveCullType(CT_FRONT_SIDED, false), 0.f, 0.f);
		applyDepthStencilState(true, false, D3D10_COMPARISON_LESS, true, D3D10_COMPARISON_ALWAYS, D3D10_STENCIL_OP_DECR);
		g_d3d10Dev->DrawIndexed(indices->getNumIndices(), 0, 0);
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
		if (g_d3d10Dev == 0) return 0;
		dx10OcclusionQuery_c *q = new dx10OcclusionQuery_c(this);
		if (q->initQuery()) {
			delete q;
			return 0;
		}
		return q;
	}

	virtual byte *getScreenShotRGB(u32 *w, u32 *h) const {
		if (g_d3d10Dev == 0 || mainBackBufferTex == 0) return 0;
		D3D10_TEXTURE2D_DESC td;
		mainBackBufferTex->GetDesc(&td);
		td.Usage = D3D10_USAGE_STAGING;
		td.BindFlags = 0;
		td.CPUAccessFlags = D3D10_CPU_ACCESS_READ;
		td.MiscFlags = 0;

		ID3D10Texture2D *staging = 0;
		if (FAILED(g_d3d10Dev->CreateTexture2D(&td, 0, &staging)) || staging == 0) {
			return 0;
		}
		g_d3d10Dev->CopyResource(staging, mainBackBufferTex);

		D3D10_MAPPED_TEXTURE2D mapped;
		if (FAILED(staging->Map(0, D3D10_MAP_READ, 0, &mapped))) {
			staging->Release();
			return 0;
		}
		const u32 outW = (st.viewPortWidth <= td.Width) ? st.viewPortWidth : td.Width;
		const u32 outH = (st.viewPortHeight <= td.Height) ? st.viewPortHeight : td.Height;
		const bool isBGRA = (td.Format == DXGI_FORMAT_B8G8R8A8_UNORM || td.Format == DXGI_FORMAT_B8G8R8X8_UNORM);
		byte *rgb = RB_AllocBottomUpRGBFromTopDown32((const byte *)mapped.pData, (u32)mapped.RowPitch, outW, outH, isBGRA);
		staging->Unmap(0);
		staging->Release();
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
		if (g_d3d10Dev == 0 || data == 0 || w == 0 || h == 0) {
			out->setInternalHandleV(0);
			return;
		}
		if (out->getInternalHandleV()) {
			freeTextureData(out);
		}
		dx10Texture_s *obj = createTextureObjectRGBA(data, w, h);
		if (obj == 0) {
			if (g_core) g_core->RedWarning("rbDX10_c::uploadTextureRGBA: CreateTexture2D(%ux%u) failed\n", w, h);
		}
		out->setInternalHandleV(obj);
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
		dx10Texture_s *obj = (dx10Texture_s *)tex->getInternalHandleV();
		if (obj) {
			delete obj;
			tex->setInternalHandleV(0);
		}
	}

	virtual bool readTextureDataRGBA(textureAPI_i *tex, byte *out) {
		if (tex == 0 || out == 0 || g_d3d10Dev == 0) return true;
		dx10Texture_s *obj = (dx10Texture_s *)tex->getInternalHandleV();
		if (obj == 0 || obj->tex == 0) return true;

		const u32 w = tex->getWidth();
		const u32 h = tex->getHeight();
		if (w == 0 || h == 0) return true;

		D3D10_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = w;
		td.Height = h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D10_USAGE_STAGING;
		td.CPUAccessFlags = D3D10_CPU_ACCESS_READ;

		ID3D10Texture2D *staging = 0;
		if (FAILED(g_d3d10Dev->CreateTexture2D(&td, 0, &staging)) || staging == 0) {
			return true;
		}
		g_d3d10Dev->CopySubresourceRegion(staging, 0, 0, 0, 0, obj->tex, 0, 0);

		D3D10_MAPPED_TEXTURE2D mapped;
		if (FAILED(staging->Map(0, D3D10_MAP_READ, 0, &mapped))) {
			staging->Release();
			return true;
		}
		RB_ReadRowsToRGBA((const byte *)mapped.pData, (u32)mapped.RowPitch, w, h, out, false);
		staging->Unmap(0);
		staging->Release();
		return false;
	}

	virtual bool setTextureDataRGBA(textureAPI_i *tex, byte *in) {
		if (tex == 0 || in == 0) return true;
		uploadTextureRGBA(tex, in, tex->getWidth(), tex->getHeight());
		return tex->getInternalHandleV() == 0;
	}

	virtual bool uploadCubeMap(cubeMapAPI_i *out, const imageData_s *in) {
		if (out == 0 || in == 0 || g_d3d10Dev == 0) return true;
		if (out->getInternalHandleV()) {
			freeCubeMap(out);
		}
		const u32 edge = in[0].w;
		if (edge == 0) return true;
		const u32 mipCount = RB_CalcMipLevelCount(edge, edge);

		arraySTD_c<byte> faceMipBytes[6];
		arraySTD_c<rbMipLevel_s> faceMipDescs[6];
		arraySTD_c<D3D10_SUBRESOURCE_DATA> subData;
		subData.resize(6 * mipCount);

		for (u32 face = 0; face < 6; face++) {
			RB_BuildMipChainRGBA(in[face].pic, in[face].w, in[face].h, faceMipBytes[face], faceMipDescs[face], false);
			for (u32 level = 0; level < mipCount; level++) {
				const u32 clampLevel = (level < faceMipDescs[face].size()) ? level : (faceMipDescs[face].size() - 1);
				const rbMipLevel_s &m = faceMipDescs[face][clampLevel];
				D3D10_SUBRESOURCE_DATA &sd = subData[face * mipCount + level];
				sd.pSysMem = faceMipBytes[face].getArray() + m.byteOffset;
				sd.SysMemPitch = m.width * 4;
				sd.SysMemSlicePitch = m.byteSize;
			}
		}

		D3D10_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = edge;
		td.Height = edge;
		td.MipLevels = mipCount;
		td.ArraySize = 6;
		td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D10_USAGE_DEFAULT;
		td.BindFlags = D3D10_BIND_SHADER_RESOURCE;
		td.MiscFlags = D3D10_RESOURCE_MISC_TEXTURECUBE;

		dx10Texture_s *cubeObj = new dx10Texture_s();
		if (FAILED(g_d3d10Dev->CreateTexture2D(&td, subData.getArray(), &cubeObj->tex)) || cubeObj->tex == 0) {
			if (g_core) g_core->RedWarning("rbDX10_c::uploadCubeMap: CreateTexture2D(TextureCube) failed\n");
			delete cubeObj;
			return true;
		}
		D3D10_SHADER_RESOURCE_VIEW_DESC srvd;
		ZeroMemory(&srvd, sizeof(srvd));
		srvd.Format = td.Format;
		srvd.ViewDimension = D3D10_SRV_DIMENSION_TEXTURECUBE;
		srvd.TextureCube.MostDetailedMip = 0;
		srvd.TextureCube.MipLevels = mipCount;
		if (FAILED(g_d3d10Dev->CreateShaderResourceView(cubeObj->tex, &srvd, &cubeObj->srv)) || cubeObj->srv == 0) {
			delete cubeObj;
			return true;
		}
		out->setInternalHandleV(cubeObj);
		return false;
	}

	virtual void freeCubeMap(cubeMapAPI_i *cm) {
		if (cm == 0) return;
		dx10Texture_s *cubeObj = (dx10Texture_s *)cm->getInternalHandleV();
		if (cubeObj) {
			delete cubeObj;
			cm->setInternalHandleV(0);
		}
	}

	virtual bool createVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || g_d3d10Dev == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyVBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;

		D3D10_BUFFER_DESC bd;
		ZeroMemory(&bd, sizeof(bd));
		bd.Usage = D3D10_USAGE_IMMUTABLE;
		bd.ByteWidth = bytes;
		bd.BindFlags = D3D10_BIND_VERTEX_BUFFER;

		D3D10_SUBRESOURCE_DATA initData;
		ZeroMemory(&initData, sizeof(initData));
		initData.pSysMem = ptr->getArray();

		ID3D10Buffer *vbo = 0;
		if (FAILED(g_d3d10Dev->CreateBuffer(&bd, &initData, &vbo)) || vbo == 0) {
			return true;
		}
		ptr->setInternalHandleVoid(vbo);
		return false;
	}

	virtual bool destroyVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		ID3D10Buffer *vbo = (ID3D10Buffer *)ptr->getInternalHandleVoid();
		vbo->Release();
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual bool createIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || g_d3d10Dev == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyIBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;

		D3D10_BUFFER_DESC bd;
		ZeroMemory(&bd, sizeof(bd));
		bd.Usage = D3D10_USAGE_IMMUTABLE;
		bd.ByteWidth = bytes;
		bd.BindFlags = D3D10_BIND_INDEX_BUFFER;

		D3D10_SUBRESOURCE_DATA initData;
		ZeroMemory(&initData, sizeof(initData));
		initData.pSysMem = ptr->getArray();

		ID3D10Buffer *ibo = 0;
		if (FAILED(g_d3d10Dev->CreateBuffer(&bd, &initData, &ibo)) || ibo == 0) {
			return true;
		}
		ptr->setInternalHandleVoid(ibo);
		return false;
	}

	virtual bool destroyIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		ID3D10Buffer *ibo = (ID3D10Buffer *)ptr->getInternalHandleVoid();
		ibo->Release();
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual void init(bool bCreateWindow) {
		QIO_PROFILE_SCOPE("DX10.Init", g_core->Milliseconds);
		if (backendInitialized) {
			return;
		}
		AUTOCVAR_RegisterAutoCvars();

		if (bCreateWindow) {
			g_sharedSDLAPI->init();
		}
		winWidth = g_sharedSDLAPI->getWinWidth();
		winHeight = g_sharedSDLAPI->getWinHeigth();
		if (winWidth == 0) winWidth = 640;
		if (winHeight == 0) winHeight = 480;
		hWnd = (HWND)g_sharedSDLAPI->getWindowHandle();
		if (hWnd == 0) {
			hWnd = GetActiveWindow();
		}

		DXGI_SWAP_CHAIN_DESC sd;
		ZeroMemory(&sd, sizeof(sd));
		sd.BufferCount = 1;
		sd.BufferDesc.Width = winWidth;
		sd.BufferDesc.Height = winHeight;
		sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		sd.BufferDesc.RefreshRate.Numerator = 60;
		sd.BufferDesc.RefreshRate.Denominator = 1;
		sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		sd.OutputWindow = hWnd;
		sd.SampleDesc.Count = 1;
		sd.SampleDesc.Quality = 0;
		sd.Windowed = TRUE;
		sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

		const char *driverLabel = "HARDWARE";
		HRESULT hr = D3D10CreateDeviceAndSwapChain(
			0, D3D10_DRIVER_TYPE_HARDWARE, 0, 0, D3D10_SDK_VERSION, &sd, &swapChain, &g_d3d10Dev);
		if (FAILED(hr) || g_d3d10Dev == 0) {
			hr = D3D10CreateDeviceAndSwapChain(
				0, D3D10_DRIVER_TYPE_WARP, 0, 0, D3D10_SDK_VERSION, &sd, &swapChain, &g_d3d10Dev);
			if (SUCCEEDED(hr) && g_d3d10Dev != 0) {
				driverLabel = "WARP";
			}
		}
		if (FAILED(hr) || g_d3d10Dev == 0) {
			hr = D3D10CreateDeviceAndSwapChain(
				0, D3D10_DRIVER_TYPE_REFERENCE, 0, 0, D3D10_SDK_VERSION, &sd, &swapChain, &g_d3d10Dev);
			if (SUCCEEDED(hr) && g_d3d10Dev != 0) {
				driverLabel = "REFERENCE";
			}
		}
		if (FAILED(hr) || g_d3d10Dev == 0 || swapChain == 0) {
			g_core->Error(ERR_FATAL, "rbDX10_c::init: D3D10CreateDeviceAndSwapChain failed (0x%08x)", (unsigned int)hr);
			return;
		}

		char adapterDescStr[256];
		strcpy(adapterDescStr, "Direct3D 10 Adapter");
		IDXGIDevice *dxgiDev = 0;
		if (SUCCEEDED(g_d3d10Dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgiDev)) && dxgiDev) {
			IDXGIAdapter *adapter = 0;
			if (SUCCEEDED(dxgiDev->GetAdapter(&adapter)) && adapter) {
				DXGI_ADAPTER_DESC ad;
				ZeroMemory(&ad, sizeof(ad));
				if (SUCCEEDED(adapter->GetDesc(&ad))) {
					WideCharToMultiByte(CP_ACP, 0, ad.Description, -1, adapterDescStr, sizeof(adapterDescStr) - 1, 0, 0);
					adapterDescStr[sizeof(adapterDescStr) - 1] = 0;
				}
				IDXGIFactory *factory = 0;
				if (SUCCEEDED(adapter->GetParent(__uuidof(IDXGIFactory), (void **)&factory)) && factory) {
					factory->MakeWindowAssociation(hWnd, DXGI_MWA_NO_ALT_ENTER);
					factory->Release();
				}
				adapter->Release();
			}
			dxgiDev->Release();
		}

		hr = swapChain->GetBuffer(0, __uuidof(ID3D10Texture2D), (void **)&mainBackBufferTex);
		if (FAILED(hr) || mainBackBufferTex == 0) {
			g_core->Error(ERR_FATAL, "rbDX10_c::init: IDXGISwapChain::GetBuffer failed (0x%08x)", (unsigned int)hr);
			return;
		}
		hr = g_d3d10Dev->CreateRenderTargetView(mainBackBufferTex, 0, &mainRTV);
		if (FAILED(hr) || mainRTV == 0) {
			g_core->Error(ERR_FATAL, "rbDX10_c::init: CreateRenderTargetView failed (0x%08x)", (unsigned int)hr);
			return;
		}

		D3D10_TEXTURE2D_DESC dsd;
		ZeroMemory(&dsd, sizeof(dsd));
		dsd.Width = winWidth;
		dsd.Height = winHeight;
		dsd.MipLevels = 1;
		dsd.ArraySize = 1;
		dsd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		dsd.SampleDesc.Count = 1;
		dsd.SampleDesc.Quality = 0;
		dsd.Usage = D3D10_USAGE_DEFAULT;
		dsd.BindFlags = D3D10_BIND_DEPTH_STENCIL;
		hr = g_d3d10Dev->CreateTexture2D(&dsd, 0, &mainDepthStencilTex);
		if (FAILED(hr) || mainDepthStencilTex == 0) {
			g_core->Error(ERR_FATAL, "rbDX10_c::init: CreateTexture2D(DepthStencil) failed (0x%08x)", (unsigned int)hr);
			return;
		}
		hr = g_d3d10Dev->CreateDepthStencilView(mainDepthStencilTex, 0, &mainDSV);
		if (FAILED(hr) || mainDSV == 0) {
			g_core->Error(ERR_FATAL, "rbDX10_c::init: CreateDepthStencilView failed (0x%08x)", (unsigned int)hr);
			return;
		}

		if (createStaticResources()) {
			g_core->Error(ERR_FATAL, "rbDX10_c::init: Failed to create D3D10 constant buffer / samplers");
			return;
		}

		st.initDefaults(RB_CLIP_D3D10_11_METAL, winWidth, winHeight);

		g_d3d10Dev->OMSetRenderTargets(1, &mainRTV, mainDSV);
		applyViewport(winWidth, winHeight, 0.f, 1.f);
		applyRasterizerState(D3D10_FILL_SOLID, CT_TWO_SIDED, 0.f, 0.f);
		blendDef_s noBlend;
		bool allMask[4] = { true, true, true, true };
		applyBlendAndColorMask(noBlend, allMask);
		applyDepthStencilState(true, true, D3D10_COMPARISON_LESS_EQUAL, false, D3D10_COMPARISON_ALWAYS, D3D10_STENCIL_OP_KEEP);

		gpuInfoString = "Direct3D 10 (SM 4.0, ";
		gpuInfoString.append(driverLabel);
		gpuInfoString.append(")\nAdapter: ");
		gpuInfoString.append(adapterDescStr);
		gpuInfoString.append("\n");
		g_core->Print("DX10_RENDERER [%s]: %s\n", driverLabel, adapterDescStr);

		backendInitialized = true;
	}

	virtual void shutdown(bool destroyWindow) {
		if (!backendInitialized) {
			return;
		}
		AUTOCVAR_UnregisterAutoCvars();
		if (g_d3d10Dev) {
			g_d3d10Dev->ClearState();
		}
		DX10_ShutdownHLSLShaders();

		for (u32 i = 0; i < 3; i++) sunShadowRT[i].destroy();
		spotShadowRT.destroy();
		for (u32 i = 0; i < 6; i++) pointShadowRT[i].destroy();
		screenRT.destroy();
		screenRT2.destroy();
		quarterRT.destroy();

		for (u32 i = 0; i < rasterCache.size(); i++) {
			if (rasterCache[i].state) rasterCache[i].state->Release();
		}
		rasterCache.clear();
		for (u32 i = 0; i < blendCache.size(); i++) {
			if (blendCache[i].state) blendCache[i].state->Release();
		}
		blendCache.clear();
		for (u32 i = 0; i < dsCache.size(); i++) {
			if (dsCache[i].state) dsCache[i].state->Release();
		}
		dsCache.clear();

		dynVB.destroy();
		dynIB.destroy();
		if (sampPointClamp)  { sampPointClamp->Release();  sampPointClamp = 0;  }
		if (sampLinearClamp) { sampLinearClamp->Release(); sampLinearClamp = 0; }
		if (sampLinearWrap)  { sampLinearWrap->Release();  sampLinearWrap = 0;  }
		if (uniformCB)       { uniformCB->Release();       uniformCB = 0;       }
		if (whiteTex)        { delete whiteTex;            whiteTex = 0;        }

		if (mainDSV)             { mainDSV->Release();             mainDSV = 0;             }
		if (mainDepthStencilTex) { mainDepthStencilTex->Release(); mainDepthStencilTex = 0; }
		if (mainRTV)             { mainRTV->Release();             mainRTV = 0;             }
		if (mainBackBufferTex)   { mainBackBufferTex->Release();   mainBackBufferTex = 0;   }
		if (swapChain) {
			swapChain->SetFullscreenState(FALSE, 0);
			swapChain->Release();
			swapChain = 0;
		}
		if (g_d3d10Dev) {
			g_d3d10Dev->Release();
			g_d3d10Dev = 0;
		}
		hWnd = 0;

		if (destroyWindow && g_sharedSDLAPI) {
			g_sharedSDLAPI->shutdown();
		}
		backendInitialized = false;
	}

	virtual void prewarmShaders() {
		if (!backendInitialized || g_d3d10Dev == 0 || g_ms == 0) {
			return;
		}
		QIO_PROFILE_SCOPE("DX10.PrewarmShaders", g_core->Milliseconds);
		arraySTD_c<rbShaderPermutation_s> perms;
		RB_CollectPrewarmPermutations(st, g_ms, gpuTexGensSupported(), perms);
		for (u32 i = 0; i < perms.size(); i++) {
			DX10_RegisterShader(perms[i]);
		}
	}
};

dx10OcclusionQuery_c::dx10OcclusionQuery_c(rbDX10_c *inOwner) : query(0), owner(inOwner), waiting(false), lastResult(0xffffffffu) {}
dx10OcclusionQuery_c::~dx10OcclusionQuery_c() {
	if (query) {
		query->Release();
		query = 0;
	}
}
bool dx10OcclusionQuery_c::initQuery() {
	if (g_d3d10Dev == 0) return true;
	D3D10_QUERY_DESC qd;
	qd.Query = D3D10_QUERY_OCCLUSION;
	qd.MiscFlags = 0;
	HRESULT hr = g_d3d10Dev->CreateQuery(&qd, &query);
	return FAILED(hr) || query == 0;
}
void dx10OcclusionQuery_c::assignSphereQuery(const vec3_c &center, float radius) {
	if (query == 0 || owner == 0 || g_d3d10Dev == 0) return;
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

	query->Begin();
	owner->drawIndexed3DBuffers(*sphereVB, *sphereIB);
	query->End();
	waiting = true;
}
bool dx10OcclusionQuery_c::isResultAvailable() const {
	if (!waiting || query == 0) return true;
	UINT64 samples = 0;
	HRESULT hr = query->GetData(&samples, sizeof(UINT64), D3D10_ASYNC_GETDATA_DONOTFLUSH);
	if (hr == S_OK) {
		lastResult = (samples > 0xffffffffULL) ? 0xffffffffu : (u32)samples;
		return true;
	}
	return false;
}
u32 dx10OcclusionQuery_c::getNumSamplesPassed() const {
	if (!waiting || query == 0) return lastResult;
	UINT64 samples = 0;
	if (query->GetData(&samples, sizeof(UINT64), 0) == S_OK) {
		lastResult = (samples > 0xffffffffULL) ? 0xffffffffu : (u32)samples;
	}
	return lastResult;
}
u32 dx10OcclusionQuery_c::waitForLatestResult() const {
	if (!waiting || query == 0) return lastResult;
	UINT64 samples = 0;
	while (query->GetData(&samples, sizeof(UINT64), 0) == S_FALSE) {
		Sleep(0);
	}
	lastResult = (samples > 0xffffffffULL) ? 0xffffffffu : (u32)samples;
	return lastResult;
}

static rbDX10_c g_staticDX10Backend;

void ShareAPIs(iFaceMgrAPI_i *iFMA) {
	g_iFaceMan = iFMA;

	g_iFaceMan->registerInterface((iFaceBase_i *)(void *)&g_staticDX10Backend, RENDERER_BACKEND_API_IDENTSTR);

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
	return QMD_REF_BACKEND_DX10;
}
