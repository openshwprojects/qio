/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// mtl_rhi.h - platform-neutral Metal command-encoder RHI for backEndMetal
#ifndef __MTL_RHI_H__
#define __MTL_RHI_H__

#include "../backEndShared/rbUniformData.h"
#include <shared/cullType.h>
#include <materialSystem/mat_public.h>
#include <api/mtrStageAPI.h>
#include <api/rbAPI.h>

struct vfsAPI_s;
struct coreAPI_s;

enum mtlPixelFormat_e {
	MTL_FMT_NONE = 0,
	MTL_FMT_RGBA8_UNORM,
	MTL_FMT_BGRA8_UNORM,
	MTL_FMT_R32_FLOAT
};

enum mtlVertexLayout_e {
	MTL_VL_3D = 0,      // 68-byte rVert_c
	MTL_VL_2D = 1,      // 20-byte r2dVert_s
	MTL_VL_SHADOW = 2   // 16-byte hashVec3_c
};

enum mtlPrimitive_e {
	MTL_PRIM_TRIANGLES = 0,
	MTL_PRIM_LINES = 1
};

enum mtlFillMode_e {
	MTL_FILL_SOLID = 0,
	MTL_FILL_WIREFRAME = 1
};

enum mtlCompare_e {
	MTL_CMP_ALWAYS = 0,
	MTL_CMP_LESS,
	MTL_CMP_LESS_EQUAL,
	MTL_CMP_EQUAL
};

enum mtlStencilOp_e {
	MTL_STENCIL_KEEP = 0,
	MTL_STENCIL_INCR,
	MTL_STENCIL_DECR
};

enum mtlSamplerKind_e {
	MTL_SAMP_LINEAR_WRAP = 0,
	MTL_SAMP_LINEAR_CLAMP = 1,
	MTL_SAMP_POINT_CLAMP = 2
};

struct mtlPipelineKey_s {
	rbShaderPermutation_s perm;
	mtlVertexLayout_e vertexLayout;
	mtlPixelFormat_e colorFormat;
	bool hasDepthStencil;
	blendDef_s blend;
	bool colorMask[4];

	mtlPipelineKey_s() {
		vertexLayout = MTL_VL_3D;
		colorFormat = MTL_FMT_RGBA8_UNORM;
		hasDepthStencil = true;
		colorMask[0] = colorMask[1] = colorMask[2] = colorMask[3] = true;
	}
};

struct mtlDepthStencilKey_s {
	bool depthEnable;
	bool depthWrite;
	mtlCompare_e depthFunc;
	bool stencilEnable;
	mtlCompare_e stencilFunc;
	mtlStencilOp_e stencilZFailOp;

	mtlDepthStencilKey_s() {
		depthEnable = true;
		depthWrite = true;
		depthFunc = MTL_CMP_LESS_EQUAL;
		stencilEnable = false;
		stencilFunc = MTL_CMP_ALWAYS;
		stencilZFailOp = MTL_STENCIL_KEEP;
	}
};

struct mtlRasterKey_s {
	mtlFillMode_e fillMode;
	cullType_e cullType;
	float depthBiasSlope;
	float depthBiasUnits;

	mtlRasterKey_s() {
		fillMode = MTL_FILL_SOLID;
		cullType = CT_TWO_SIDED;
		depthBiasSlope = 0.f;
		depthBiasUnits = 0.f;
	}
};

class mtlBuffer_i {
public:
	virtual ~mtlBuffer_i() {}
};

class mtlTexture_i {
public:
	virtual ~mtlTexture_i() {}
	virtual u32 getWidth() const = 0;
	virtual u32 getHeight() const = 0;
	virtual bool isCubeMap() const = 0;
};

class mtlRenderTarget_i {
public:
	virtual ~mtlRenderTarget_i() {}
	virtual u32 getWidth() const = 0;
	virtual u32 getHeight() const = 0;
	virtual mtlPixelFormat_e getColorFormat() const = 0;
	virtual bool hasDepthStencil() const = 0;
	virtual mtlTexture_i *getColorTexture() = 0;
};

class mtlOcclusionQuery_i {
public:
	virtual ~mtlOcclusionQuery_i() {}
	virtual bool isResultAvailable() const = 0;
	virtual u32 getNumSamplesPassed() const = 0;
	virtual u32 waitForLatestResult() const = 0;
};

class mtlDevice_i {
public:
	virtual ~mtlDevice_i() {}

	virtual bool init(void *windowHandle, u32 width, u32 height) = 0;
	virtual void shutdown() = 0;
	virtual const char *getInfoString() const = 0;
	virtual mtlPixelFormat_e getSwapChainColorFormat() const = 0;

	// Frame & RenderCommandEncoder lifecycle (target == 0 targets main swapchain drawable)
	virtual void beginFrame(mtlRenderTarget_i *initialTarget, const float clearRGBA[4]) = 0;
	virtual void beginRenderPass(mtlRenderTarget_i *target, bool clearColor, const float clearRGBA[4],
		bool clearDepth, float depthVal, bool clearStencil, u8 stencilVal) = 0;
	virtual void clearActiveDepthStencil(bool clearDepth, bool clearStencil, float depthVal, u8 stencilVal) = 0;
	virtual void endFrameAndPresent() = 0;

	// Encoder state binding
	virtual void setViewport(u32 w, u32 h, float minDepth, float maxDepth) = 0;
	virtual bool setRenderPipeline(const mtlPipelineKey_s &key) = 0;
	virtual void setDepthStencilState(const mtlDepthStencilKey_s &key) = 0;
	virtual void setRasterState(const mtlRasterKey_s &key) = 0;
	virtual void setUniforms(const rbUniformBuffer_s &u, const rbShaderPermutation_s &perm) = 0;
	virtual void setFragmentTextures(mtlTexture_i *const textures[RB_NUM_TEXSLOTS]) = 0;
	virtual void setFragmentSamplers(mtlSamplerKind_e s0, mtlSamplerKind_e s1, mtlSamplerKind_e s2) = 0;

	// Draw calls (static GPU buffers or transient CPU byte uploads)
	virtual void drawIndexed(mtlPrimitive_e prim, const mtlBuffer_i *vb, const void *cpuVerts, u32 vertBytes, u32 vertStride,
		const mtlBuffer_i *ib, const void *cpuIndices, u32 indexBytes, bool index32Bit, u32 numIndices) = 0;
	virtual void drawPrimitives(mtlPrimitive_e prim, const void *cpuVerts, u32 vertBytes, u32 vertStride, u32 numVerts) = 0;

	// GPU resource creation
	virtual mtlBuffer_i *createStaticBuffer(const void *data, u32 numBytes, bool isIndexBuffer) = 0;
	virtual void destroyBuffer(mtlBuffer_i *buf) = 0;

	virtual mtlTexture_i *createTexture2DRGBA(const byte *rgba, u32 w, u32 h) = 0;
	virtual mtlTexture_i *createCubeMapRGBA(const imageData_s *faces6) = 0;
	virtual bool readTexture2DRGBA(mtlTexture_i *tex, byte *outRGBA) = 0;
	virtual void destroyTexture(mtlTexture_i *tex) = 0;

	virtual mtlRenderTarget_i *createRenderTarget(u32 w, u32 h, mtlPixelFormat_e fmt, bool withDepthStencil) = 0;
	virtual void destroyRenderTarget(mtlRenderTarget_i *rt) = 0;

	// Visibility / occlusion queries
	virtual mtlOcclusionQuery_i *createOcclusionQuery() = 0;
	virtual void destroyOcclusionQuery(mtlOcclusionQuery_i *q) = 0;
	virtual void beginOcclusionQuery(mtlOcclusionQuery_i *q) = 0;
	virtual void endOcclusionQuery(mtlOcclusionQuery_i *q) = 0;

	// Backbuffer readback (bottom-up RGB matching RB_AllocBottomUpRGBFromTopDown32)
	virtual byte *readBackBufferRGB(u32 maxW, u32 maxH, u32 *outW, u32 *outH) = 0;
};

mtlDevice_i *MTL_CreateDevice(vfsAPI_s *vfs, coreAPI_s *core);
void MTL_DestroyDevice(mtlDevice_i *dev);

#endif // __MTL_RHI_H__
