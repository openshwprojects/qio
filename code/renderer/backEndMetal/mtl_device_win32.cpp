/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// mtl_device_win32.cpp - Windows MSL-validating RHI execution backend for backEndMetal
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

#include "mtl_rhi.h"
#include "mtl_msl_validator.h"
#include "../backEndShared/rbImageUtils.h"
#include "../backEndShared/rbD3DCompiler.h"

#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <shared/array.h>
#include <shared/str.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

static const D3D11_INPUT_ELEMENT_DESC g_mtlWin32Vert3D[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "COLOR",    0, DXGI_FORMAT_R8G8B8A8_UNORM,  0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT,    0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 56, D3D11_INPUT_PER_VERTEX_DATA, 0 }
};

static const D3D11_INPUT_ELEMENT_DESC g_mtlWin32Vert2D[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }
};

static const D3D11_INPUT_ELEMENT_DESC g_mtlWin32VertShadow[] = {
	{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "COLOR",    0, DXGI_FORMAT_R8G8B8A8_UNORM,  0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT,    0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	{ "BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }
};

static DXGI_FORMAT MTLWin32_ToDXGIFormat(mtlPixelFormat_e fmt) {
	switch (fmt) {
		case MTL_FMT_RGBA8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
		case MTL_FMT_BGRA8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM;
		case MTL_FMT_R32_FLOAT:   return DXGI_FORMAT_R32_FLOAT;
		default:                  return DXGI_FORMAT_R8G8B8A8_UNORM;
	}
}

static D3D11_COMPARISON_FUNC MTLWin32_ToCompare(mtlCompare_e c) {
	switch (c) {
		case MTL_CMP_ALWAYS:     return D3D11_COMPARISON_ALWAYS;
		case MTL_CMP_LESS:       return D3D11_COMPARISON_LESS;
		case MTL_CMP_LESS_EQUAL: return D3D11_COMPARISON_LESS_EQUAL;
		case MTL_CMP_EQUAL:      return D3D11_COMPARISON_EQUAL;
		default:                 return D3D11_COMPARISON_ALWAYS;
	}
}

static D3D11_STENCIL_OP MTLWin32_ToStencilOp(mtlStencilOp_e op) {
	switch (op) {
		case MTL_STENCIL_KEEP: return D3D11_STENCIL_OP_KEEP;
		case MTL_STENCIL_INCR: return D3D11_STENCIL_OP_INCR;
		case MTL_STENCIL_DECR: return D3D11_STENCIL_OP_DECR;
		default:               return D3D11_STENCIL_OP_KEEP;
	}
}

static D3D11_BLEND MTLWin32_MapBlendColor(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return D3D11_BLEND_ZERO;
		case BM_ONE:                 return D3D11_BLEND_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return D3D11_BLEND_INV_SRC_COLOR;
		case BM_ONE_MINUS_DST_COLOR: return D3D11_BLEND_INV_DEST_COLOR;
		case BM_ONE_MINUS_SRC_ALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return D3D11_BLEND_INV_DEST_ALPHA;
		case BM_DST_COLOR:           return D3D11_BLEND_DEST_COLOR;
		case BM_DST_ALPHA:           return D3D11_BLEND_DEST_ALPHA;
		case BM_SRC_COLOR:           return D3D11_BLEND_SRC_COLOR;
		case BM_SRC_ALPHA:           return D3D11_BLEND_SRC_ALPHA;
		case BM_SRC_ALPHA_SATURATE:  return D3D11_BLEND_SRC_ALPHA_SAT;
		default:                     return D3D11_BLEND_ONE;
	}
}

static D3D11_BLEND MTLWin32_MapBlendAlpha(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return D3D11_BLEND_ZERO;
		case BM_ONE:                 return D3D11_BLEND_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return D3D11_BLEND_INV_SRC_ALPHA;
		case BM_ONE_MINUS_DST_COLOR: return D3D11_BLEND_INV_DEST_ALPHA;
		case BM_ONE_MINUS_SRC_ALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return D3D11_BLEND_INV_DEST_ALPHA;
		case BM_DST_COLOR:           return D3D11_BLEND_DEST_ALPHA;
		case BM_DST_ALPHA:           return D3D11_BLEND_DEST_ALPHA;
		case BM_SRC_COLOR:           return D3D11_BLEND_SRC_ALPHA;
		case BM_SRC_ALPHA:           return D3D11_BLEND_SRC_ALPHA;
		case BM_SRC_ALPHA_SATURATE:  return D3D11_BLEND_ONE;
		default:                     return D3D11_BLEND_ONE;
	}
}

class mtlWin32Buffer_c : public mtlBuffer_i {
public:
	ID3D11Buffer *buf;
	mtlWin32Buffer_c(ID3D11Buffer *inBuf) : buf(inBuf) {}
	virtual ~mtlWin32Buffer_c() {
		if (buf) {
			buf->Release();
			buf = 0;
		}
	}
};

class mtlWin32Texture_c : public mtlTexture_i {
public:
	ID3D11Texture2D *tex;
	ID3D11ShaderResourceView *srv;
	u32 w, h;
	bool cube;
	bool owned;

	mtlWin32Texture_c(ID3D11Texture2D *inTex, ID3D11ShaderResourceView *inSRV, u32 inW, u32 inH, bool inCube, bool inOwned)
		: tex(inTex), srv(inSRV), w(inW), h(inH), cube(inCube), owned(inOwned) {}
	virtual ~mtlWin32Texture_c() {
		if (owned) {
			if (srv) srv->Release();
			if (tex) tex->Release();
		}
		srv = 0;
		tex = 0;
	}
	virtual u32 getWidth() const { return w; }
	virtual u32 getHeight() const { return h; }
	virtual bool isCubeMap() const { return cube; }
};

class mtlWin32RenderTarget_c : public mtlRenderTarget_i {
public:
	ID3D11Texture2D *colorTex;
	ID3D11RenderTargetView *rtv;
	ID3D11ShaderResourceView *srv;
	ID3D11Texture2D *dsTex;
	ID3D11DepthStencilView *dsv;
	mtlWin32Texture_c *colorWrapper;
	mtlPixelFormat_e fmt;
	u32 w, h;

	mtlWin32RenderTarget_c()
		: colorTex(0), rtv(0), srv(0), dsTex(0), dsv(0), colorWrapper(0), fmt(MTL_FMT_RGBA8_UNORM), w(0), h(0) {}
	virtual ~mtlWin32RenderTarget_c() {
		delete colorWrapper;
		colorWrapper = 0;
		if (dsv)      { dsv->Release();      dsv = 0;      }
		if (dsTex)    { dsTex->Release();    dsTex = 0;    }
		if (srv)      { srv->Release();      srv = 0;      }
		if (rtv)      { rtv->Release();      rtv = 0;      }
		if (colorTex) { colorTex->Release(); colorTex = 0; }
	}
	virtual u32 getWidth() const { return w; }
	virtual u32 getHeight() const { return h; }
	virtual mtlPixelFormat_e getColorFormat() const { return fmt; }
	virtual bool hasDepthStencil() const { return dsv != 0; }
	virtual mtlTexture_i *getColorTexture() { return colorWrapper; }
};

class mtlWin32OcclusionQuery_c : public mtlOcclusionQuery_i {
public:
	ID3D11DeviceContext *ctx;
	ID3D11Query *query;
	bool issued;
	mutable u32 lastSamples;

	mtlWin32OcclusionQuery_c(ID3D11DeviceContext *inCtx, ID3D11Query *inQ)
		: ctx(inCtx), query(inQ), issued(false), lastSamples(0xffffffffu) {}
	virtual ~mtlWin32OcclusionQuery_c() {
		if (query) {
			query->Release();
			query = 0;
		}
	}
	virtual bool isResultAvailable() const {
		if (!issued || query == 0 || ctx == 0) return true;
		UINT64 val = 0;
		if (ctx->GetData(query, &val, sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) {
			lastSamples = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
			return true;
		}
		return false;
	}
	virtual u32 getNumSamplesPassed() const {
		if (!issued || query == 0 || ctx == 0) return lastSamples;
		UINT64 val = 0;
		if (ctx->GetData(query, &val, sizeof(UINT64), 0) == S_OK) {
			lastSamples = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
		}
		return lastSamples;
	}
	virtual u32 waitForLatestResult() const {
		if (!issued || query == 0 || ctx == 0) return lastSamples;
		UINT64 val = 0;
		while (ctx->GetData(query, &val, sizeof(UINT64), 0) == S_FALSE) {
			Sleep(0);
		}
		lastSamples = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
		return lastSamples;
	}
};

struct mtlWin32Shader_s {
	rbShaderPermutation_s perm;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *ps;
	ID3D11InputLayout *il3D;
	ID3D11InputLayout *il2D;
	ID3D11InputLayout *ilShadow;

	mtlWin32Shader_s() : vs(0), ps(0), il3D(0), il2D(0), ilShadow(0) {}
	void destroy() {
		if (ilShadow) { ilShadow->Release(); ilShadow = 0; }
		if (il2D)     { il2D->Release();     il2D = 0;     }
		if (il3D)     { il3D->Release();     il3D = 0;     }
		if (vs)       { vs->Release();       vs = 0;       }
		if (ps)       { ps->Release();       ps = 0;       }
	}
};

struct mtlWin32BlendEntry_s {
	BOOL blendEnable;
	u16 src;
	u16 dst;
	UINT8 writeMask;
	ID3D11BlendState *state;
};

struct mtlWin32RasterEntry_s {
	mtlRasterKey_s key;
	ID3D11RasterizerState *state;
};

struct mtlWin32DSEntry_s {
	mtlDepthStencilKey_s key;
	ID3D11DepthStencilState *state;
};

struct mtlWin32DynBuf_s {
	ID3D11Buffer *buf;
	u32 cap;
	UINT bindFlag;

	mtlWin32DynBuf_s() : buf(0), cap(0), bindFlag(D3D11_BIND_VERTEX_BUFFER) {}
	void destroy() {
		if (buf) { buf->Release(); buf = 0; }
		cap = 0;
	}
	ID3D11Buffer *upload(ID3D11Device *dev, ID3D11DeviceContext *ctx, const void *src, u32 bytes) {
		if (dev == 0 || ctx == 0 || src == 0 || bytes == 0) return 0;
		if (buf == 0 || bytes > cap) {
			destroy();
			u32 newCap = (bytes * 2 > 65536u) ? (bytes * 2) : 65536u;
			newCap = (newCap + 15u) & ~15u;
			D3D11_BUFFER_DESC bd;
			ZeroMemory(&bd, sizeof(bd));
			bd.Usage = D3D11_USAGE_DYNAMIC;
			bd.ByteWidth = newCap;
			bd.BindFlags = bindFlag;
			bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			if (FAILED(dev->CreateBuffer(&bd, 0, &buf)) || buf == 0) return 0;
			cap = newCap;
		}
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(ctx->Map(buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == 0) return 0;
		memcpy(mapped.pData, src, bytes);
		ctx->Unmap(buf, 0);
		return buf;
	}
};

class mtlWin32Device_c : public mtlDevice_i {
	vfsAPI_s *vfs;
	coreAPI_s *core;
	str infoStr;
	u32 winW, winH;

	ID3D11Device *dev;
	ID3D11DeviceContext *ctx;
	D3D_FEATURE_LEVEL featureLevel;
	IDXGISwapChain *swapChain;
	ID3D11Texture2D *mainBB;
	ID3D11RenderTargetView *mainRTV;
	ID3D11Texture2D *mainDS;
	ID3D11DepthStencilView *mainDSV;

	ID3D11Buffer *uniformCB;
	mtlWin32DynBuf_s dynVB;
	mtlWin32DynBuf_s dynIB;

	ID3D11SamplerState *sampLinearWrap;
	ID3D11SamplerState *sampLinearClamp;
	ID3D11SamplerState *sampPointClamp;

	mtlWin32RenderTarget_c *activeRT;
	bool mslTypeValidated[RB_NUM_SHADER_TYPES];
	bool mslTypeValid[RB_NUM_SHADER_TYPES];

	arraySTD_c<mtlWin32Shader_s *> shaderCache;
	arraySTD_c<mtlWin32BlendEntry_s> blendCache;
	arraySTD_c<mtlWin32RasterEntry_s> rasterCache;
	arraySTD_c<mtlWin32DSEntry_s> dsCache;

public:
	mtlWin32Device_c(vfsAPI_s *inVfs, coreAPI_s *inCore)
		: vfs(inVfs), core(inCore), winW(640), winH(480),
		  dev(0), ctx(0), featureLevel(D3D_FEATURE_LEVEL_11_0),
		  swapChain(0), mainBB(0), mainRTV(0), mainDS(0), mainDSV(0),
		  uniformCB(0), sampLinearWrap(0), sampLinearClamp(0), sampPointClamp(0),
		  activeRT(0)
	{
		dynVB.bindFlag = D3D11_BIND_VERTEX_BUFFER;
		dynIB.bindFlag = D3D11_BIND_INDEX_BUFFER;
		for (u32 i = 0; i < RB_NUM_SHADER_TYPES; i++) {
			mslTypeValidated[i] = false;
			mslTypeValid[i] = false;
		}
	}

	virtual ~mtlWin32Device_c() {
		shutdown();
	}

	virtual mtlPixelFormat_e getSwapChainColorFormat() const {
		return MTL_FMT_RGBA8_UNORM;
	}

	virtual const char *getInfoString() const {
		return infoStr.c_str();
	}

	bool ensureMSLValidated(rbShaderType_e st) {
		if ((int)st < 0 || st >= RB_NUM_SHADER_TYPES) return true;
		if (!mslTypeValidated[st]) {
			mslTypeValidated[st] = true;
			str combined;
			str err;
			mslTypeValid[st] = !MTL_LoadAndValidateMSLShader(vfs, core, st, combined, err);
		}
		return !mslTypeValid[st];
	}

	void unbindAllSRVs() {
		if (ctx == 0) return;
		ID3D11ShaderResourceView *nulls[RB_NUM_TEXSLOTS];
		memset(nulls, 0, sizeof(nulls));
		ctx->PSSetShaderResources(0, RB_NUM_TEXSLOTS, nulls);
	}

	virtual bool init(void *windowHandle, u32 width, u32 height) {
		winW = width ? width : 640;
		winH = height ? height : 480;
		HWND hWnd = (HWND)windowHandle;
		if (hWnd == 0) hWnd = GetActiveWindow();

		// Validate all 7 Apple Metal (.metal) shader translation units from Qio's VFS up front
		u32 validCount = 0;
		for (u32 i = 0; i < RB_NUM_SHADER_TYPES; i++) {
			if (!ensureMSLValidated((rbShaderType_e)i)) {
				validCount++;
			}
		}
		if (validCount != RB_NUM_SHADER_TYPES) {
			if (core) {
				core->RedWarning("mtlWin32Device_c::init: Only %u/%u MSL shaders passed validation\n",
					validCount, (u32)RB_NUM_SHADER_TYPES);
			}
			return true;
		}

		DXGI_SWAP_CHAIN_DESC sd;
		ZeroMemory(&sd, sizeof(sd));
		sd.BufferCount = 1;
		sd.BufferDesc.Width = winW;
		sd.BufferDesc.Height = winH;
		sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		sd.BufferDesc.RefreshRate.Numerator = 60;
		sd.BufferDesc.RefreshRate.Denominator = 1;
		sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		sd.OutputWindow = hWnd;
		sd.SampleDesc.Count = 1;
		sd.SampleDesc.Quality = 0;
		sd.Windowed = TRUE;
		sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

		static const D3D_FEATURE_LEVEL reqLevels[] = {
			D3D_FEATURE_LEVEL_11_0,
			D3D_FEATURE_LEVEL_10_1,
			D3D_FEATURE_LEVEL_10_0
		};
		const UINT numLevels = sizeof(reqLevels) / sizeof(reqLevels[0]);
		const char *driverLabel = "HARDWARE";

		HRESULT hr = D3D11CreateDeviceAndSwapChain(
			0, D3D_DRIVER_TYPE_HARDWARE, 0, 0, reqLevels, numLevels,
			D3D11_SDK_VERSION, &sd, &swapChain, &dev, &featureLevel, &ctx);
		if (FAILED(hr) || dev == 0 || ctx == 0) {
			hr = D3D11CreateDeviceAndSwapChain(
				0, D3D_DRIVER_TYPE_WARP, 0, 0, reqLevels, numLevels,
				D3D11_SDK_VERSION, &sd, &swapChain, &dev, &featureLevel, &ctx);
			if (SUCCEEDED(hr) && dev) driverLabel = "WARP";
		}
		if (FAILED(hr) || dev == 0 || ctx == 0 || swapChain == 0) {
			return true;
		}

		char adapterDescStr[256];
		strcpy(adapterDescStr, "Windows GPU");
		IDXGIDevice *dxgiDev = 0;
		if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgiDev)) && dxgiDev) {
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

		if (FAILED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&mainBB)) || mainBB == 0) return true;
		if (FAILED(dev->CreateRenderTargetView(mainBB, 0, &mainRTV)) || mainRTV == 0) return true;

		D3D11_TEXTURE2D_DESC dsd;
		ZeroMemory(&dsd, sizeof(dsd));
		dsd.Width = winW;
		dsd.Height = winH;
		dsd.MipLevels = 1;
		dsd.ArraySize = 1;
		dsd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		dsd.SampleDesc.Count = 1;
		dsd.Usage = D3D11_USAGE_DEFAULT;
		dsd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		if (FAILED(dev->CreateTexture2D(&dsd, 0, &mainDS)) || mainDS == 0) return true;
		if (FAILED(dev->CreateDepthStencilView(mainDS, 0, &mainDSV)) || mainDSV == 0) return true;

		D3D11_BUFFER_DESC cbd;
		ZeroMemory(&cbd, sizeof(cbd));
		cbd.Usage = D3D11_USAGE_DYNAMIC;
		cbd.ByteWidth = sizeof(rbUniformBuffer_s);
		cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(dev->CreateBuffer(&cbd, 0, &uniformCB)) || uniformCB == 0) return true;

		D3D11_SAMPLER_DESC smd;
		ZeroMemory(&smd, sizeof(smd));
		smd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		smd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
		smd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
		smd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
		smd.MaxAnisotropy = 1;
		smd.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
		smd.MinLOD = 0.f;
		smd.MaxLOD = D3D11_FLOAT32_MAX;
		if (FAILED(dev->CreateSamplerState(&smd, &sampLinearWrap))) return true;

		smd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
		smd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
		smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		if (FAILED(dev->CreateSamplerState(&smd, &sampLinearClamp))) return true;

		smd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
		if (FAILED(dev->CreateSamplerState(&smd, &sampPointClamp))) return true;

		infoStr = "Metal RHI (7/7 MSL Shaders Validated, Win32-D3D11 Execution Bridge [";
		infoStr.append(driverLabel);
		infoStr.append("])\nAdapter: ");
		infoStr.append(adapterDescStr);
		infoStr.append("\n");
		if (core) {
			core->Print("METAL_RENDERER [7/7 MSL Validated, Win32-D3D11 Bridge, %s]: %s\n", driverLabel, adapterDescStr);
		}
		return false;
	}

	virtual void shutdown() {
		if (ctx) {
			ctx->ClearState();
		}
		for (u32 i = 0; i < shaderCache.size(); i++) {
			shaderCache[i]->destroy();
			delete shaderCache[i];
		}
		shaderCache.clear();
		RB_ShutdownD3DCompiler();

		for (u32 i = 0; i < blendCache.size(); i++) {
			if (blendCache[i].state) blendCache[i].state->Release();
		}
		blendCache.clear();
		for (u32 i = 0; i < rasterCache.size(); i++) {
			if (rasterCache[i].state) rasterCache[i].state->Release();
		}
		rasterCache.clear();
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
		if (mainDSV)         { mainDSV->Release();         mainDSV = 0;         }
		if (mainDS)          { mainDS->Release();          mainDS = 0;          }
		if (mainRTV)         { mainRTV->Release();         mainRTV = 0;         }
		if (mainBB)          { mainBB->Release();          mainBB = 0;          }
		if (swapChain) {
			swapChain->SetFullscreenState(FALSE, 0);
			swapChain->Release();
			swapChain = 0;
		}
		if (ctx) { ctx->Release(); ctx = 0; }
		if (dev) { dev->Release(); dev = 0; }
		activeRT = 0;
		for (u32 i = 0; i < RB_NUM_SHADER_TYPES; i++) {
			mslTypeValidated[i] = false;
			mslTypeValid[i] = false;
		}
	}

	virtual void beginFrame(mtlRenderTarget_i *initialTarget, const float clearRGBA[4]) {
		beginRenderPass(initialTarget, true, clearRGBA, true, 1.0f, true, 0);
	}

	virtual void beginRenderPass(mtlRenderTarget_i *target, bool clearColor, const float clearRGBA[4],
		bool clearDepth, float depthVal, bool clearStencil, u8 stencilVal)
	{
		if (ctx == 0) return;
		unbindAllSRVs();
		activeRT = (mtlWin32RenderTarget_c *)target;
		ID3D11RenderTargetView *rtv = activeRT ? activeRT->rtv : mainRTV;
		ID3D11DepthStencilView *dsv = activeRT ? activeRT->dsv : mainDSV;
		ctx->OMSetRenderTargets(1, &rtv, dsv);
		if (clearColor && rtv && clearRGBA) {
			ctx->ClearRenderTargetView(rtv, clearRGBA);
		}
		if (dsv && (clearDepth || clearStencil)) {
			UINT flags = (clearDepth ? D3D11_CLEAR_DEPTH : 0) | (clearStencil ? D3D11_CLEAR_STENCIL : 0);
			ctx->ClearDepthStencilView(dsv, flags, depthVal, stencilVal);
		}
	}

	virtual void clearActiveDepthStencil(bool clearDepth, bool clearStencil, float depthVal, u8 stencilVal) {
		if (ctx == 0 || (!clearDepth && !clearStencil)) return;
		ID3D11DepthStencilView *dsv = activeRT ? activeRT->dsv : mainDSV;
		if (dsv) {
			UINT flags = (clearDepth ? D3D11_CLEAR_DEPTH : 0) | (clearStencil ? D3D11_CLEAR_STENCIL : 0);
			ctx->ClearDepthStencilView(dsv, flags, depthVal, stencilVal);
		}
	}

	virtual void endFrameAndPresent() {
		if (swapChain) {
			swapChain->Present(0, 0);
		}
	}

	virtual void setViewport(u32 w, u32 h, float minDepth, float maxDepth) {
		if (ctx == 0) return;
		D3D11_VIEWPORT vp;
		vp.TopLeftX = 0.f;
		vp.TopLeftY = 0.f;
		vp.Width = (FLOAT)(w ? w : 1);
		vp.Height = (FLOAT)(h ? h : 1);
		vp.MinDepth = minDepth;
		vp.MaxDepth = maxDepth;
		ctx->RSSetViewports(1, &vp);
	}

	mtlWin32Shader_s *getOrCreateShader(const rbShaderPermutation_s &perm) {
		if (ensureMSLValidated(perm.shaderType)) {
			return 0;
		}
		for (u32 i = 0; i < shaderCache.size(); i++) {
			if (shaderCache[i]->perm.equals(perm)) {
				return shaderCache[i];
			}
		}
		const char *vsProfile = (featureLevel >= D3D_FEATURE_LEVEL_11_0) ? "vs_5_0" : "vs_4_0";
		const char *psProfile = (featureLevel >= D3D_FEATURE_LEVEL_11_0) ? "ps_5_0" : "ps_4_0";

		arraySTD_c<byte> vsBytes;
		arraySTD_c<byte> psBytes;
		bool vsErr = RB_CompileUnifiedHLSL(vfs, core, perm.shaderType, perm, "VSMain", vsProfile, 11, vsBytes);
		bool psErr = RB_CompileUnifiedHLSL(vfs, core, perm.shaderType, perm, "PSMain", psProfile, 11, psBytes);

		mtlWin32Shader_s *sh = new mtlWin32Shader_s();
		sh->perm = perm;
		if (!vsErr && !psErr && vsBytes.size() > 0 && psBytes.size() > 0) {
			if (SUCCEEDED(dev->CreateVertexShader(vsBytes.getArray(), vsBytes.size(), 0, &sh->vs)) &&
				SUCCEEDED(dev->CreatePixelShader(psBytes.getArray(), psBytes.size(), 0, &sh->ps)))
			{
				if (perm.shaderType == RB_SHADER_2D) {
					dev->CreateInputLayout(g_mtlWin32Vert2D, 2, vsBytes.getArray(), vsBytes.size(), &sh->il2D);
				} else {
					dev->CreateInputLayout(g_mtlWin32Vert3D, 7, vsBytes.getArray(), vsBytes.size(), &sh->il3D);
					if (perm.shaderType == RB_SHADER_DEPTH_PASS) {
						dev->CreateInputLayout(g_mtlWin32VertShadow, 7, vsBytes.getArray(), vsBytes.size(), &sh->ilShadow);
					}
				}
			}
		}
		shaderCache.push_back(sh);
		return sh;
	}

	virtual bool setRenderPipeline(const mtlPipelineKey_s &key) {
		if (dev == 0 || ctx == 0) return true;
		mtlWin32Shader_s *sh = getOrCreateShader(key.perm);
		if (sh == 0 || sh->vs == 0 || sh->ps == 0) return true;

		ID3D11InputLayout *il = sh->il3D;
		if (key.vertexLayout == MTL_VL_2D) il = sh->il2D;
		else if (key.vertexLayout == MTL_VL_SHADOW) il = sh->ilShadow;
		if (il == 0) return true;

		ctx->IASetInputLayout(il);
		ctx->VSSetShader(sh->vs, 0, 0);
		ctx->PSSetShader(sh->ps, 0, 0);

		UINT8 wmask = 0;
		if (key.colorMask[0]) wmask |= D3D11_COLOR_WRITE_ENABLE_RED;
		if (key.colorMask[1]) wmask |= D3D11_COLOR_WRITE_ENABLE_GREEN;
		if (key.colorMask[2]) wmask |= D3D11_COLOR_WRITE_ENABLE_BLUE;
		if (key.colorMask[3]) wmask |= D3D11_COLOR_WRITE_ENABLE_ALPHA;
		const BOOL blendEn = key.blend.isNonZero() ? TRUE : FALSE;
		const float bf[4] = { 0.f, 0.f, 0.f, 0.f };

		for (u32 i = 0; i < blendCache.size(); i++) {
			const mtlWin32BlendEntry_s &b = blendCache[i];
			if (b.blendEnable == blendEn && b.src == key.blend.src && b.dst == key.blend.dst && b.writeMask == wmask) {
				ctx->OMSetBlendState(b.state, bf, 0xffffffffu);
				return false;
			}
		}

		D3D11_BLEND_DESC bd;
		ZeroMemory(&bd, sizeof(bd));
		bd.RenderTarget[0].BlendEnable = blendEn;
		bd.RenderTarget[0].SrcBlend = blendEn ? MTLWin32_MapBlendColor(key.blend.src) : D3D11_BLEND_ONE;
		bd.RenderTarget[0].DestBlend = blendEn ? MTLWin32_MapBlendColor(key.blend.dst) : D3D11_BLEND_ZERO;
		bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		bd.RenderTarget[0].SrcBlendAlpha = blendEn ? MTLWin32_MapBlendAlpha(key.blend.src) : D3D11_BLEND_ONE;
		bd.RenderTarget[0].DestBlendAlpha = blendEn ? MTLWin32_MapBlendAlpha(key.blend.dst) : D3D11_BLEND_ZERO;
		bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
		bd.RenderTarget[0].RenderTargetWriteMask = wmask;

		ID3D11BlendState *bs = 0;
		if (SUCCEEDED(dev->CreateBlendState(&bd, &bs)) && bs) {
			mtlWin32BlendEntry_s e;
			e.blendEnable = blendEn;
			e.src = key.blend.src;
			e.dst = key.blend.dst;
			e.writeMask = wmask;
			e.state = bs;
			blendCache.push_back(e);
			ctx->OMSetBlendState(bs, bf, 0xffffffffu);
		}
		return false;
	}

	virtual void setDepthStencilState(const mtlDepthStencilKey_s &key) {
		if (dev == 0 || ctx == 0) return;
		for (u32 i = 0; i < dsCache.size(); i++) {
			const mtlDepthStencilKey_s &k = dsCache[i].key;
			if (k.depthEnable == key.depthEnable && k.depthWrite == key.depthWrite &&
				k.depthFunc == key.depthFunc && k.stencilEnable == key.stencilEnable &&
				k.stencilFunc == key.stencilFunc && k.stencilZFailOp == key.stencilZFailOp)
			{
				ctx->OMSetDepthStencilState(dsCache[i].state, 0);
				return;
			}
		}

		D3D11_DEPTH_STENCIL_DESC dd;
		ZeroMemory(&dd, sizeof(dd));
		dd.DepthEnable = key.depthEnable ? TRUE : FALSE;
		dd.DepthWriteMask = key.depthWrite ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
		dd.DepthFunc = MTLWin32_ToCompare(key.depthFunc);
		dd.StencilEnable = key.stencilEnable ? TRUE : FALSE;
		dd.StencilReadMask = 0xFF;
		dd.StencilWriteMask = 0xFF;
		dd.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
		dd.FrontFace.StencilDepthFailOp = MTLWin32_ToStencilOp(key.stencilZFailOp);
		dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
		dd.FrontFace.StencilFunc = MTLWin32_ToCompare(key.stencilFunc);
		dd.BackFace = dd.FrontFace;

		ID3D11DepthStencilState *dss = 0;
		if (SUCCEEDED(dev->CreateDepthStencilState(&dd, &dss)) && dss) {
			mtlWin32DSEntry_s e;
			e.key = key;
			e.state = dss;
			dsCache.push_back(e);
			ctx->OMSetDepthStencilState(dss, 0);
		}
	}

	virtual void setRasterState(const mtlRasterKey_s &key) {
		if (dev == 0 || ctx == 0) return;
		for (u32 i = 0; i < rasterCache.size(); i++) {
			const mtlRasterKey_s &k = rasterCache[i].key;
			if (k.fillMode == key.fillMode && k.cullType == key.cullType &&
				k.depthBiasSlope == key.depthBiasSlope && k.depthBiasUnits == key.depthBiasUnits)
			{
				ctx->RSSetState(rasterCache[i].state);
				return;
			}
		}

		D3D11_RASTERIZER_DESC rd;
		ZeroMemory(&rd, sizeof(rd));
		rd.FillMode = (key.fillMode == MTL_FILL_WIREFRAME) ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
		if (key.cullType == CT_TWO_SIDED) rd.CullMode = D3D11_CULL_NONE;
		else if (key.cullType == CT_BACK_SIDED) rd.CullMode = D3D11_CULL_BACK;
		else rd.CullMode = D3D11_CULL_FRONT;
		rd.FrontCounterClockwise = TRUE;
		rd.DepthBias = (INT)key.depthBiasUnits;
		rd.DepthBiasClamp = 0.f;
		rd.SlopeScaledDepthBias = key.depthBiasSlope;
		rd.DepthClipEnable = TRUE;

		ID3D11RasterizerState *rs = 0;
		if (SUCCEEDED(dev->CreateRasterizerState(&rd, &rs)) && rs) {
			mtlWin32RasterEntry_s e;
			e.key = key;
			e.state = rs;
			rasterCache.push_back(e);
			ctx->RSSetState(rs);
		}
	}

	virtual void setUniforms(const rbUniformBuffer_s &inU, const rbShaderPermutation_s &perm) {
		if (ctx == 0 || uniformCB == 0) return;
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (SUCCEEDED(ctx->Map(uniformCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) && mapped.pData) {
			rbUniformBuffer_s *dst = (rbUniformBuffer_s *)mapped.pData;
			memcpy(dst, &inU, sizeof(rbUniformBuffer_s));
			dst->permFlags[0] = perm.flags;
			dst->permFlags[1] = (u32)perm.reliefMappingMode;
			dst->permFlags[2] = (u32)perm.cubeMapMode;
			dst->permFlags[3] = (u32)perm.postProcessMode;
			ctx->Unmap(uniformCB, 0);
		}
		ctx->VSSetConstantBuffers(0, 1, &uniformCB);
		ctx->PSSetConstantBuffers(0, 1, &uniformCB);
	}

	virtual void setFragmentTextures(mtlTexture_i *const textures[RB_NUM_TEXSLOTS]) {
		if (ctx == 0) return;
		ID3D11ShaderResourceView *srvs[RB_NUM_TEXSLOTS];
		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			const mtlWin32Texture_c *t = (const mtlWin32Texture_c *)textures[i];
			srvs[i] = t ? t->srv : 0;
		}
		ctx->PSSetShaderResources(0, RB_NUM_TEXSLOTS, srvs);
	}

	ID3D11SamplerState *pickSampler(mtlSamplerKind_e k) const {
		if (k == MTL_SAMP_LINEAR_CLAMP) return sampLinearClamp;
		if (k == MTL_SAMP_POINT_CLAMP) return sampPointClamp;
		return sampLinearWrap;
	}

	virtual void setFragmentSamplers(mtlSamplerKind_e s0, mtlSamplerKind_e s1, mtlSamplerKind_e s2) {
		if (ctx == 0) return;
		ID3D11SamplerState *samps[3] = { pickSampler(s0), pickSampler(s1), pickSampler(s2) };
		ctx->PSSetSamplers(0, 3, samps);
	}

	virtual void drawIndexed(mtlPrimitive_e prim, const mtlBuffer_i *vb, const void *cpuVerts, u32 vertBytes, u32 vertStride,
		const mtlBuffer_i *ib, const void *cpuIndices, u32 indexBytes, bool index32Bit, u32 numIndices)
	{
		if (ctx == 0 || numIndices == 0) return;
		ID3D11Buffer *d3dVB = vb ? ((const mtlWin32Buffer_c *)vb)->buf : dynVB.upload(dev, ctx, cpuVerts, vertBytes);
		ID3D11Buffer *d3dIB = ib ? ((const mtlWin32Buffer_c *)ib)->buf : dynIB.upload(dev, ctx, cpuIndices, indexBytes);
		if (d3dVB == 0 || d3dIB == 0) return;

		UINT stride = vertStride;
		UINT offset = 0;
		ctx->IASetVertexBuffers(0, 1, &d3dVB, &stride, &offset);
		ctx->IASetIndexBuffer(d3dIB, index32Bit ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, 0);
		ctx->IASetPrimitiveTopology((prim == MTL_PRIM_LINES) ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx->DrawIndexed(numIndices, 0, 0);
	}

	virtual void drawPrimitives(mtlPrimitive_e prim, const void *cpuVerts, u32 vertBytes, u32 vertStride, u32 numVerts) {
		if (ctx == 0 || numVerts == 0) return;
		ID3D11Buffer *d3dVB = dynVB.upload(dev, ctx, cpuVerts, vertBytes);
		if (d3dVB == 0) return;
		UINT stride = vertStride;
		UINT offset = 0;
		ctx->IASetVertexBuffers(0, 1, &d3dVB, &stride, &offset);
		ctx->IASetPrimitiveTopology((prim == MTL_PRIM_LINES) ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx->Draw(numVerts, 0);
	}

	virtual mtlBuffer_i *createStaticBuffer(const void *data, u32 numBytes, bool isIndexBuffer) {
		if (dev == 0 || data == 0 || numBytes == 0) return 0;
		D3D11_BUFFER_DESC bd;
		ZeroMemory(&bd, sizeof(bd));
		bd.Usage = D3D11_USAGE_IMMUTABLE;
		bd.ByteWidth = numBytes;
		bd.BindFlags = isIndexBuffer ? D3D11_BIND_INDEX_BUFFER : D3D11_BIND_VERTEX_BUFFER;

		D3D11_SUBRESOURCE_DATA sd;
		ZeroMemory(&sd, sizeof(sd));
		sd.pSysMem = data;

		ID3D11Buffer *b = 0;
		if (FAILED(dev->CreateBuffer(&bd, &sd, &b)) || b == 0) return 0;
		return new mtlWin32Buffer_c(b);
	}

	virtual void destroyBuffer(mtlBuffer_i *buf) {
		delete buf;
	}

	virtual mtlTexture_i *createTexture2DRGBA(const byte *rgba, u32 w, u32 h) {
		if (dev == 0 || rgba == 0 || w == 0 || h == 0) return 0;
		arraySTD_c<byte> mipBytes;
		arraySTD_c<rbMipLevel_s> mipDescs;
		RB_BuildMipChainRGBA(rgba, w, h, mipBytes, mipDescs, false);

		arraySTD_c<D3D11_SUBRESOURCE_DATA> subData;
		subData.resize(mipDescs.size());
		for (u32 i = 0; i < mipDescs.size(); i++) {
			subData[i].pSysMem = mipBytes.getArray() + mipDescs[i].byteOffset;
			subData[i].SysMemPitch = mipDescs[i].width * 4;
			subData[i].SysMemSlicePitch = mipDescs[i].byteSize;
		}

		D3D11_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = w;
		td.Height = h;
		td.MipLevels = mipDescs.size();
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		ID3D11Texture2D *tex = 0;
		if (FAILED(dev->CreateTexture2D(&td, subData.getArray(), &tex)) || tex == 0) return 0;

		D3D11_SHADER_RESOURCE_VIEW_DESC srvd;
		ZeroMemory(&srvd, sizeof(srvd));
		srvd.Format = td.Format;
		srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		srvd.Texture2D.MipLevels = td.MipLevels;
		ID3D11ShaderResourceView *srv = 0;
		if (FAILED(dev->CreateShaderResourceView(tex, &srvd, &srv)) || srv == 0) {
			tex->Release();
			return 0;
		}
		return new mtlWin32Texture_c(tex, srv, w, h, false, true);
	}

	virtual mtlTexture_i *createCubeMapRGBA(const imageData_s *faces6) {
		if (dev == 0 || faces6 == 0 || faces6[0].w == 0) return 0;
		const u32 edge = faces6[0].w;
		const u32 mipCount = RB_CalcMipLevelCount(edge, edge);

		arraySTD_c<byte> faceMipBytes[6];
		arraySTD_c<rbMipLevel_s> faceMipDescs[6];
		arraySTD_c<D3D11_SUBRESOURCE_DATA> subData;
		subData.resize(6 * mipCount);

		for (u32 face = 0; face < 6; face++) {
			RB_BuildMipChainRGBA(faces6[face].pic, faces6[face].w, faces6[face].h, faceMipBytes[face], faceMipDescs[face], false);
			for (u32 level = 0; level < mipCount; level++) {
				const u32 cl = (level < faceMipDescs[face].size()) ? level : (faceMipDescs[face].size() - 1);
				const rbMipLevel_s &m = faceMipDescs[face][cl];
				D3D11_SUBRESOURCE_DATA &sd = subData[face * mipCount + level];
				sd.pSysMem = faceMipBytes[face].getArray() + m.byteOffset;
				sd.SysMemPitch = m.width * 4;
				sd.SysMemSlicePitch = m.byteSize;
			}
		}

		D3D11_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = edge;
		td.Height = edge;
		td.MipLevels = mipCount;
		td.ArraySize = 6;
		td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;

		ID3D11Texture2D *tex = 0;
		if (FAILED(dev->CreateTexture2D(&td, subData.getArray(), &tex)) || tex == 0) return 0;

		D3D11_SHADER_RESOURCE_VIEW_DESC srvd;
		ZeroMemory(&srvd, sizeof(srvd));
		srvd.Format = td.Format;
		srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE;
		srvd.TextureCube.MipLevels = mipCount;
		ID3D11ShaderResourceView *srv = 0;
		if (FAILED(dev->CreateShaderResourceView(tex, &srvd, &srv)) || srv == 0) {
			tex->Release();
			return 0;
		}
		return new mtlWin32Texture_c(tex, srv, edge, edge, true, true);
	}

	virtual bool readTexture2DRGBA(mtlTexture_i *tex, byte *outRGBA) {
		if (dev == 0 || ctx == 0 || tex == 0 || outRGBA == 0) return true;
		mtlWin32Texture_c *wt = (mtlWin32Texture_c *)tex;
		if (wt->tex == 0 || wt->w == 0 || wt->h == 0) return true;

		D3D11_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = wt->w;
		td.Height = wt->h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_STAGING;
		td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

		ID3D11Texture2D *staging = 0;
		if (FAILED(dev->CreateTexture2D(&td, 0, &staging)) || staging == 0) return true;
		ctx->CopySubresourceRegion(staging, 0, 0, 0, 0, wt->tex, 0, 0);

		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
			staging->Release();
			return true;
		}
		RB_ReadRowsToRGBA((const byte *)mapped.pData, (u32)mapped.RowPitch, wt->w, wt->h, outRGBA, false);
		ctx->Unmap(staging, 0);
		staging->Release();
		return false;
	}

	virtual void destroyTexture(mtlTexture_i *tex) {
		delete tex;
	}

	virtual mtlRenderTarget_i *createRenderTarget(u32 w, u32 h, mtlPixelFormat_e fmt, bool withDepthStencil) {
		if (dev == 0 || w == 0 || h == 0) return 0;
		DXGI_FORMAT dxFmt = MTLWin32_ToDXGIFormat(fmt);

		D3D11_TEXTURE2D_DESC td;
		ZeroMemory(&td, sizeof(td));
		td.Width = w;
		td.Height = h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = dxFmt;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

		mtlWin32RenderTarget_c *rt = new mtlWin32RenderTarget_c();
		if (FAILED(dev->CreateTexture2D(&td, 0, &rt->colorTex)) || rt->colorTex == 0 ||
			FAILED(dev->CreateRenderTargetView(rt->colorTex, 0, &rt->rtv)) || rt->rtv == 0 ||
			FAILED(dev->CreateShaderResourceView(rt->colorTex, 0, &rt->srv)) || rt->srv == 0)
		{
			delete rt;
			return 0;
		}

		if (withDepthStencil) {
			D3D11_TEXTURE2D_DESC dd;
			ZeroMemory(&dd, sizeof(dd));
			dd.Width = w;
			dd.Height = h;
			dd.MipLevels = 1;
			dd.ArraySize = 1;
			dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			dd.SampleDesc.Count = 1;
			dd.Usage = D3D11_USAGE_DEFAULT;
			dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
			if (FAILED(dev->CreateTexture2D(&dd, 0, &rt->dsTex)) || rt->dsTex == 0 ||
				FAILED(dev->CreateDepthStencilView(rt->dsTex, 0, &rt->dsv)) || rt->dsv == 0)
			{
				delete rt;
				return 0;
			}
		}

		rt->colorWrapper = new mtlWin32Texture_c(rt->colorTex, rt->srv, w, h, false, false);
		rt->fmt = fmt;
		rt->w = w;
		rt->h = h;
		return rt;
	}

	virtual void destroyRenderTarget(mtlRenderTarget_i *rt) {
		delete rt;
	}

	virtual mtlOcclusionQuery_i *createOcclusionQuery() {
		if (dev == 0 || ctx == 0) return 0;
		D3D11_QUERY_DESC qd;
		qd.Query = D3D11_QUERY_OCCLUSION;
		qd.MiscFlags = 0;
		ID3D11Query *q = 0;
		if (FAILED(dev->CreateQuery(&qd, &q)) || q == 0) return 0;
		return new mtlWin32OcclusionQuery_c(ctx, q);
	}

	virtual void destroyOcclusionQuery(mtlOcclusionQuery_i *q) {
		delete q;
	}

	virtual void beginOcclusionQuery(mtlOcclusionQuery_i *q) {
		if (ctx == 0 || q == 0) return;
		mtlWin32OcclusionQuery_c *wq = (mtlWin32OcclusionQuery_c *)q;
		ctx->Begin(wq->query);
	}

	virtual void endOcclusionQuery(mtlOcclusionQuery_i *q) {
		if (ctx == 0 || q == 0) return;
		mtlWin32OcclusionQuery_c *wq = (mtlWin32OcclusionQuery_c *)q;
		ctx->End(wq->query);
		wq->issued = true;
	}

	virtual byte *readBackBufferRGB(u32 maxW, u32 maxH, u32 *outW, u32 *outH) {
		if (dev == 0 || ctx == 0 || mainBB == 0) return 0;
		D3D11_TEXTURE2D_DESC td;
		mainBB->GetDesc(&td);
		td.Usage = D3D11_USAGE_STAGING;
		td.BindFlags = 0;
		td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		td.MiscFlags = 0;

		ID3D11Texture2D *staging = 0;
		if (FAILED(dev->CreateTexture2D(&td, 0, &staging)) || staging == 0) return 0;
		ctx->CopyResource(staging, mainBB);

		D3D11_MAPPED_SUBRESOURCE mapped;
		if (FAILED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
			staging->Release();
			return 0;
		}
		const u32 w = (maxW <= td.Width) ? maxW : td.Width;
		const u32 h = (maxH <= td.Height) ? maxH : td.Height;
		const bool isBGRA = (td.Format == DXGI_FORMAT_B8G8R8A8_UNORM || td.Format == DXGI_FORMAT_B8G8R8X8_UNORM);
		byte *rgb = RB_AllocBottomUpRGBFromTopDown32((const byte *)mapped.pData, (u32)mapped.RowPitch, w, h, isBGRA);
		ctx->Unmap(staging, 0);
		staging->Release();
		if (outW) *outW = w;
		if (outH) *outH = h;
		return rgb;
	}
};

mtlDevice_i *MTL_CreateDevice(vfsAPI_s *vfs, coreAPI_s *core) {
	return new mtlWin32Device_c(vfs, core);
}

void MTL_DestroyDevice(mtlDevice_i *dev) {
	delete dev;
}

#endif // _WIN32
