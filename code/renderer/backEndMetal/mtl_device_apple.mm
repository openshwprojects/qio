/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// mtl_device_apple.mm - native Apple macOS Objective-C++ Metal RHI implementation
#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include "mtl_rhi.h"
#include "mtl_msl_validator.h"
#include "../backEndShared/rbImageUtils.h"

#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <shared/array.h>
#include <shared/str.h>

static MTLPixelFormat MTL_ToNativePixelFormat(mtlPixelFormat_e fmt) {
	switch (fmt) {
		case MTL_FMT_RGBA8_UNORM: return MTLPixelFormatRGBA8Unorm;
		case MTL_FMT_BGRA8_UNORM: return MTLPixelFormatBGRA8Unorm;
		case MTL_FMT_R32_FLOAT:   return MTLPixelFormatR32Float;
		default:                  return MTLPixelFormatInvalid;
	}
}

static MTLCompareFunction MTL_ToNativeCompare(mtlCompare_e c) {
	switch (c) {
		case MTL_CMP_ALWAYS:     return MTLCompareFunctionAlways;
		case MTL_CMP_LESS:       return MTLCompareFunctionLess;
		case MTL_CMP_LESS_EQUAL: return MTLCompareFunctionLessEqual;
		case MTL_CMP_EQUAL:      return MTLCompareFunctionEqual;
		default:                 return MTLCompareFunctionAlways;
	}
}

static MTLStencilOperation MTL_ToNativeStencilOp(mtlStencilOp_e op) {
	switch (op) {
		case MTL_STENCIL_KEEP: return MTLStencilOperationKeep;
		case MTL_STENCIL_INCR: return MTLStencilOperationIncrementClamp;
		case MTL_STENCIL_DECR: return MTLStencilOperationDecrementClamp;
		default:               return MTLStencilOperationKeep;
	}
}

static MTLBlendFactor MTL_MapBlendColor(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return MTLBlendFactorZero;
		case BM_ONE:                 return MTLBlendFactorOne;
		case BM_ONE_MINUS_SRC_COLOR: return MTLBlendFactorOneMinusSourceColor;
		case BM_ONE_MINUS_DST_COLOR: return MTLBlendFactorOneMinusDestinationColor;
		case BM_ONE_MINUS_SRC_ALPHA: return MTLBlendFactorOneMinusSourceAlpha;
		case BM_ONE_MINUS_DST_ALPHA: return MTLBlendFactorOneMinusDestinationAlpha;
		case BM_DST_COLOR:           return MTLBlendFactorDestinationColor;
		case BM_DST_ALPHA:           return MTLBlendFactorDestinationAlpha;
		case BM_SRC_COLOR:           return MTLBlendFactorSourceColor;
		case BM_SRC_ALPHA:           return MTLBlendFactorSourceAlpha;
		case BM_SRC_ALPHA_SATURATE:  return MTLBlendFactorSourceAlphaSaturated;
		default:                     return MTLBlendFactorOne;
	}
}

static MTLBlendFactor MTL_MapBlendAlpha(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return MTLBlendFactorZero;
		case BM_ONE:                 return MTLBlendFactorOne;
		case BM_ONE_MINUS_SRC_COLOR: return MTLBlendFactorOneMinusSourceAlpha;
		case BM_ONE_MINUS_DST_COLOR: return MTLBlendFactorOneMinusDestinationAlpha;
		case BM_ONE_MINUS_SRC_ALPHA: return MTLBlendFactorOneMinusSourceAlpha;
		case BM_ONE_MINUS_DST_ALPHA: return MTLBlendFactorOneMinusDestinationAlpha;
		case BM_DST_COLOR:           return MTLBlendFactorDestinationAlpha;
		case BM_DST_ALPHA:           return MTLBlendFactorDestinationAlpha;
		case BM_SRC_COLOR:           return MTLBlendFactorSourceAlpha;
		case BM_SRC_ALPHA:           return MTLBlendFactorSourceAlpha;
		case BM_SRC_ALPHA_SATURATE:  return MTLBlendFactorOne;
		default:                     return MTLBlendFactorOne;
	}
}

class mtlAppleBuffer_c : public mtlBuffer_i {
public:
	id<MTLBuffer> buf;
	u32 byteSize;
	mtlAppleBuffer_c(id<MTLBuffer> inBuf, u32 inBytes) : buf(inBuf), byteSize(inBytes) {}
	virtual ~mtlAppleBuffer_c() {
		if (buf) {
			[buf release];
			buf = nil;
		}
	}
};

class mtlAppleTexture_c : public mtlTexture_i {
public:
	id<MTLTexture> tex;
	u32 w, h;
	bool cube;
	bool owned;

	mtlAppleTexture_c(id<MTLTexture> inTex, u32 inW, u32 inH, bool inCube, bool inOwned)
		: tex(inTex), w(inW), h(inH), cube(inCube), owned(inOwned) {}
	virtual ~mtlAppleTexture_c() {
		if (owned && tex) {
			[tex release];
		}
		tex = nil;
	}
	virtual u32 getWidth() const { return w; }
	virtual u32 getHeight() const { return h; }
	virtual bool isCubeMap() const { return cube; }
};

class mtlAppleRenderTarget_c : public mtlRenderTarget_i {
public:
	id<MTLTexture> colorTex;
	id<MTLTexture> dsTex;
	mtlAppleTexture_c *colorWrapper;
	mtlPixelFormat_e fmt;
	u32 w, h;

	mtlAppleRenderTarget_c()
		: colorTex(nil), dsTex(nil), colorWrapper(0), fmt(MTL_FMT_RGBA8_UNORM), w(0), h(0) {}
	virtual ~mtlAppleRenderTarget_c() {
		if (colorWrapper) {
			delete colorWrapper;
			colorWrapper = 0;
		}
		if (dsTex) {
			[dsTex release];
			dsTex = nil;
		}
		if (colorTex) {
			[colorTex release];
			colorTex = nil;
		}
	}
	virtual u32 getWidth() const { return w; }
	virtual u32 getHeight() const { return h; }
	virtual mtlPixelFormat_e getColorFormat() const { return fmt; }
	virtual bool hasDepthStencil() const { return dsTex != nil; }
	virtual mtlTexture_i *getColorTexture() { return colorWrapper; }
};

class mtlAppleOcclusionQuery_c : public mtlOcclusionQuery_i {
public:
	id<MTLBuffer> visBuf;
	u32 byteOffset;
	mutable u32 cachedSamples;

	mtlAppleOcclusionQuery_c(id<MTLBuffer> inBuf, u32 inOfs)
		: visBuf(inBuf), byteOffset(inOfs), cachedSamples(0xffffffffu) {}
	virtual ~mtlAppleOcclusionQuery_c() {}
	virtual bool isResultAvailable() const {
		return visBuf != nil;
	}
	virtual u32 getNumSamplesPassed() const {
		if (visBuf == nil) return cachedSamples;
		const uint64_t *ptr = (const uint64_t *)((const byte *)[visBuf contents] + byteOffset);
		uint64_t val = *ptr;
		cachedSamples = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
		return cachedSamples;
	}
	virtual u32 waitForLatestResult() const {
		return getNumSamplesPassed();
	}
};

struct mtlAppleShaderLib_s {
	bool attempted;
	id<MTLLibrary> lib;
	id<MTLFunction> vsFunc;
	id<MTLFunction> fsFunc;

	mtlAppleShaderLib_s() : attempted(false), lib(nil), vsFunc(nil), fsFunc(nil) {}
};

struct mtlApplePipelineEntry_s {
	rbShaderType_e shaderType;
	mtlVertexLayout_e vertexLayout;
	mtlPixelFormat_e colorFormat;
	bool hasDepthStencil;
	u16 blendSrc;
	u16 blendDst;
	u8 writeMask;
	id<MTLRenderPipelineState> pso;
};

struct mtlAppleDSEntry_s {
	mtlDepthStencilKey_s key;
	id<MTLDepthStencilState> dss;
};

class mtlAppleDevice_c : public mtlDevice_i {
	vfsAPI_s *vfs;
	coreAPI_s *core;
	str infoStr;
	u32 winW, winH;

	id<MTLDevice> device;
	id<MTLCommandQueue> cmdQueue;
	CAMetalLayer *metalLayer;
	id<MTLTexture> mainDepthStencil;

	id<CAMetalDrawable> curDrawable;
	id<MTLCommandBuffer> curCmdBuf;
	id<MTLRenderCommandEncoder> curEncoder;
	mtlAppleRenderTarget_c *activeTarget;

	id<MTLSamplerState> sampLinearWrap;
	id<MTLSamplerState> sampLinearClamp;
	id<MTLSamplerState> sampPointClamp;

	id<MTLBuffer> visResultBuffer;
	u32 nextVisSlotOffset;

	arraySTD_c<id<MTLBuffer> > transientBuffers;
	id<MTLBuffer> activeRingBuf;
	u32 ringCapacity;
	u32 ringOffset;

	mtlAppleShaderLib_s shaderLibs[RB_NUM_SHADER_TYPES];
	arraySTD_c<mtlApplePipelineEntry_s> psoCache;
	arraySTD_c<mtlAppleDSEntry_s> dsCache;

	MTLViewport lastViewport;
	bool hasLastViewport;

public:
	mtlAppleDevice_c(vfsAPI_s *inVfs, coreAPI_s *inCore)
		: vfs(inVfs), core(inCore), winW(640), winH(480),
		  device(nil), cmdQueue(nil), metalLayer(nil), mainDepthStencil(nil),
		  curDrawable(nil), curCmdBuf(nil), curEncoder(nil), activeTarget(0),
		  sampLinearWrap(nil), sampLinearClamp(nil), sampPointClamp(nil),
		  visResultBuffer(nil), nextVisSlotOffset(0),
		  activeRingBuf(nil), ringCapacity(4 * 1024 * 1024), ringOffset(0),
		  hasLastViewport(false)
	{
	}

	virtual ~mtlAppleDevice_c() {
		shutdown();
	}

	virtual mtlPixelFormat_e getSwapChainColorFormat() const {
		return MTL_FMT_BGRA8_UNORM;
	}

	virtual const char *getInfoString() const {
		return infoStr.c_str();
	}

	MTLVertexDescriptor *buildVertexDescriptor(mtlVertexLayout_e vl) {
		MTLVertexDescriptor *vd = [MTLVertexDescriptor vertexDescriptor];
		if (vl == MTL_VL_2D) {
			vd.attributes[0].format = MTLVertexFormatFloat3;
			vd.attributes[0].offset = 0;
			vd.attributes[0].bufferIndex = 0;
			vd.attributes[1].format = MTLVertexFormatFloat2;
			vd.attributes[1].offset = 12;
			vd.attributes[1].bufferIndex = 0;
			vd.layouts[0].stride = 20;
			vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
		} else if (vl == MTL_VL_SHADOW) {
			vd.attributes[0].format = MTLVertexFormatFloat3;
			vd.attributes[1].format = MTLVertexFormatFloat3;
			vd.attributes[2].format = MTLVertexFormatUChar4Normalized;
			vd.attributes[3].format = MTLVertexFormatFloat2;
			vd.attributes[4].format = MTLVertexFormatFloat2;
			vd.attributes[5].format = MTLVertexFormatFloat3;
			vd.attributes[6].format = MTLVertexFormatFloat3;
			for (u32 i = 0; i < 7; i++) {
				vd.attributes[i].offset = 0;
				vd.attributes[i].bufferIndex = 0;
			}
			vd.layouts[0].stride = 16;
			vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
		} else {
			vd.attributes[0].format = MTLVertexFormatFloat3;
			vd.attributes[0].offset = 0;
			vd.attributes[1].format = MTLVertexFormatFloat3;
			vd.attributes[1].offset = 12;
			vd.attributes[2].format = MTLVertexFormatUChar4Normalized;
			vd.attributes[2].offset = 24;
			vd.attributes[3].format = MTLVertexFormatFloat2;
			vd.attributes[3].offset = 28;
			vd.attributes[4].format = MTLVertexFormatFloat2;
			vd.attributes[4].offset = 36;
			vd.attributes[5].format = MTLVertexFormatFloat3;
			vd.attributes[5].offset = 44;
			vd.attributes[6].format = MTLVertexFormatFloat3;
			vd.attributes[6].offset = 56;
			for (u32 i = 0; i < 7; i++) {
				vd.attributes[i].bufferIndex = 0;
			}
			vd.layouts[0].stride = 68;
			vd.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
		}
		return vd;
	}

	bool ensureShaderLibLoaded(rbShaderType_e st) {
		if ((int)st < 0 || st >= RB_NUM_SHADER_TYPES) return true;
		mtlAppleShaderLib_s &entry = shaderLibs[st];
		if (entry.attempted) {
			return (entry.vsFunc == nil || entry.fsFunc == nil);
		}
		entry.attempted = true;

		str combinedMSL;
		str valErr;
		if (MTL_LoadAndValidateMSLShader(vfs, core, st, combinedMSL, valErr)) {
			return true;
		}

		NSString *src = [NSString stringWithUTF8String:combinedMSL.c_str()];
		NSError *err = nil;
		MTLCompileOptions *opts = [[MTLCompileOptions alloc] init];
		entry.lib = [device newLibraryWithSource:src options:opts error:&err];
		[opts release];
		if (entry.lib == nil) {
			if (core && err) {
				core->RedWarning("mtlAppleDevice_c: newLibraryWithSource failed for %s: %s\n",
					MTL_GetShaderMSLFileName(st), [[err localizedDescription] UTF8String]);
			}
			return true;
		}
		entry.vsFunc = [entry.lib newFunctionWithName:@"VSMain"];
		entry.fsFunc = [entry.lib newFunctionWithName:@"FSMain"];
		if (entry.vsFunc == nil || entry.fsFunc == nil) {
			if (core) {
				core->RedWarning("mtlAppleDevice_c: missing VSMain/FSMain in %s\n", MTL_GetShaderMSLFileName(st));
			}
			return true;
		}
		return false;
	}

	void endCurrentEncoder() {
		if (curEncoder) {
			[curEncoder endEncoding];
			curEncoder = nil;
		}
	}

	void openEncoder(mtlAppleRenderTarget_c *rt,
		MTLLoadAction colorLoad, const float clearRGBA[4],
		MTLLoadAction depthLoad, float depthVal,
		MTLLoadAction stencilLoad, u8 stencilVal)
	{
		endCurrentEncoder();
		if (curCmdBuf == nil) {
			curCmdBuf = [[cmdQueue commandBuffer] retain];
		}

		id<MTLTexture> colorTex = rt ? rt->colorTex : (curDrawable ? curDrawable.texture : nil);
		id<MTLTexture> dsTex = rt ? rt->dsTex : mainDepthStencil;
		if (colorTex == nil) return;

		MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
		rpd.colorAttachments[0].texture = colorTex;
		rpd.colorAttachments[0].loadAction = colorLoad;
		rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
		if (clearRGBA) {
			rpd.colorAttachments[0].clearColor = MTLClearColorMake(clearRGBA[0], clearRGBA[1], clearRGBA[2], clearRGBA[3]);
		}
		if (dsTex) {
			rpd.depthAttachment.texture = dsTex;
			rpd.depthAttachment.loadAction = depthLoad;
			rpd.depthAttachment.storeAction = MTLStoreActionStore;
			rpd.depthAttachment.clearDepth = depthVal;

			rpd.stencilAttachment.texture = dsTex;
			rpd.stencilAttachment.loadAction = stencilLoad;
			rpd.stencilAttachment.storeAction = MTLStoreActionStore;
			rpd.stencilAttachment.clearStencil = stencilVal;
		}
		if (visResultBuffer) {
			rpd.visibilityResultBuffer = visResultBuffer;
		}

		activeTarget = rt;
		curEncoder = [curCmdBuf renderCommandEncoderWithDescriptor:rpd];
		[curEncoder setFrontFacingWinding:MTLWindingCounterClockwise];
		if (hasLastViewport) {
			[curEncoder setViewport:lastViewport];
		}
	}

	id<MTLBuffer> allocTransientSlice(const void *src, u32 numBytes, u32 *outOffset) {
		if (device == nil || src == 0 || numBytes == 0) return nil;
		const u32 aligned = (numBytes + 15u) & ~15u;
		if (activeRingBuf == nil || (ringOffset + aligned) > ringCapacity) {
			if (activeRingBuf) {
				transientBuffers.push_back(activeRingBuf);
				activeRingBuf = nil;
			}
			u32 nextCap = (aligned * 2 > ringCapacity) ? (aligned * 2) : ringCapacity;
			activeRingBuf = [device newBufferWithLength:nextCap options:MTLResourceStorageModeShared];
			if (activeRingBuf == nil) return nil;
			ringCapacity = nextCap;
			ringOffset = 0;
		}
		memcpy((byte *)[activeRingBuf contents] + ringOffset, src, numBytes);
		*outOffset = ringOffset;
		ringOffset += aligned;
		return activeRingBuf;
	}

	virtual bool init(void *windowHandle, u32 width, u32 height) {
		NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
		winW = width ? width : 640;
		winH = height ? height : 480;

		device = MTLCreateSystemDefaultDevice();
		if (device == nil) {
			if (core) core->RedWarning("mtlAppleDevice_c::init: MTLCreateSystemDefaultDevice returned nil\n");
			[pool drain];
			return true;
		}
		cmdQueue = [device newCommandQueue];
		if (cmdQueue == nil) {
			[pool drain];
			return true;
		}

		metalLayer = [[CAMetalLayer layer] retain];
		metalLayer.device = device;
		metalLayer.pixelFormat = MTLPixelFormatBGRA8Unorm;
		metalLayer.framebufferOnly = NO;
		metalLayer.drawableSize = CGSizeMake(winW, winH);

		NSWindow *nsWin = nil;
		if (windowHandle) {
			id obj = (id)windowHandle;
			if ([obj isKindOfClass:[NSWindow class]]) {
				nsWin = (NSWindow *)obj;
			}
		}
		if (nsWin == nil && NSApp != nil) {
			nsWin = [NSApp mainWindow];
			if (nsWin == nil && [[NSApp windows] count] > 0) {
				nsWin = [[NSApp windows] objectAtIndex:0];
			}
		}
		if (nsWin != nil && [nsWin contentView] != nil) {
			NSView *view = [nsWin contentView];
			[view setWantsLayer:YES];
			[view setLayer:metalLayer];
		}

		MTLTextureDescriptor *dsDesc = [MTLTextureDescriptor
			texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float_Stencil8
			width:winW height:winH mipmapped:NO];
		dsDesc.storageMode = MTLStorageModePrivate;
		dsDesc.usage = MTLTextureUsageRenderTarget;
		mainDepthStencil = [device newTextureWithDescriptor:dsDesc];
		if (mainDepthStencil == nil) {
			[pool drain];
			return true;
		}

		MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
		sd.minFilter = MTLSamplerMinMagFilterLinear;
		sd.magFilter = MTLSamplerMinMagFilterLinear;
		sd.mipFilter = MTLSamplerMipFilterLinear;
		sd.sAddressMode = MTLSamplerAddressModeRepeat;
		sd.tAddressMode = MTLSamplerAddressModeRepeat;
		sd.rAddressMode = MTLSamplerAddressModeRepeat;
		sampLinearWrap = [device newSamplerStateWithDescriptor:sd];

		sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
		sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
		sd.rAddressMode = MTLSamplerAddressModeClampToEdge;
		sampLinearClamp = [device newSamplerStateWithDescriptor:sd];

		sd.minFilter = MTLSamplerMinMagFilterNearest;
		sd.magFilter = MTLSamplerMinMagFilterNearest;
		sd.mipFilter = MTLSamplerMipFilterNearest;
		sampPointClamp = [device newSamplerStateWithDescriptor:sd];
		[sd release];

		visResultBuffer = [device newBufferWithLength:65536 options:MTLResourceStorageModeShared];
		activeRingBuf = [device newBufferWithLength:ringCapacity options:MTLResourceStorageModeShared];

		const char *devName = [[device name] UTF8String];
		infoStr = "Apple Metal (Native MTLDevice)\nAdapter: ";
		infoStr.append(devName ? devName : "Apple GPU");
		infoStr.append("\n");
		if (core) {
			core->Print("METAL_RENDERER [Native Apple Metal]: %s\n", devName ? devName : "Apple GPU");
		}
		[pool drain];
		return false;
	}

	virtual void shutdown() {
		endCurrentEncoder();
		if (curCmdBuf) {
			[curCmdBuf release];
			curCmdBuf = nil;
		}
		if (curDrawable) {
			[curDrawable release];
			curDrawable = nil;
		}
		for (u32 i = 0; i < psoCache.size(); i++) {
			if (psoCache[i].pso) [psoCache[i].pso release];
		}
		psoCache.clear();
		for (u32 i = 0; i < dsCache.size(); i++) {
			if (dsCache[i].dss) [dsCache[i].dss release];
		}
		dsCache.clear();
		for (u32 i = 0; i < RB_NUM_SHADER_TYPES; i++) {
			if (shaderLibs[i].vsFunc) { [shaderLibs[i].vsFunc release]; shaderLibs[i].vsFunc = nil; }
			if (shaderLibs[i].fsFunc) { [shaderLibs[i].fsFunc release]; shaderLibs[i].fsFunc = nil; }
			if (shaderLibs[i].lib)    { [shaderLibs[i].lib release];    shaderLibs[i].lib = nil;    }
			shaderLibs[i].attempted = false;
		}
		for (u32 i = 0; i < transientBuffers.size(); i++) {
			if (transientBuffers[i]) [transientBuffers[i] release];
		}
		transientBuffers.clear();
		if (activeRingBuf)    { [activeRingBuf release];    activeRingBuf = nil;    }
		if (visResultBuffer)  { [visResultBuffer release];  visResultBuffer = nil;  }
		if (sampPointClamp)   { [sampPointClamp release];   sampPointClamp = nil;   }
		if (sampLinearClamp)  { [sampLinearClamp release];  sampLinearClamp = nil;  }
		if (sampLinearWrap)   { [sampLinearWrap release];   sampLinearWrap = nil;   }
		if (mainDepthStencil) { [mainDepthStencil release]; mainDepthStencil = nil; }
		if (metalLayer)       { [metalLayer release];       metalLayer = nil;       }
		if (cmdQueue)         { [cmdQueue release];         cmdQueue = nil;         }
		if (device)           { [device release];           device = nil;           }
	}

	virtual void beginFrame(mtlRenderTarget_i *initialTarget, const float clearRGBA[4]) {
		NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
		for (u32 i = 0; i < transientBuffers.size(); i++) {
			if (transientBuffers[i]) [transientBuffers[i] release];
		}
		transientBuffers.clear();
		ringOffset = 0;

		if (curDrawable) {
			[curDrawable release];
			curDrawable = nil;
		}
		curDrawable = [[metalLayer nextDrawable] retain];
		if (curCmdBuf) {
			[curCmdBuf release];
			curCmdBuf = nil;
		}
		curCmdBuf = [[cmdQueue commandBuffer] retain];

		openEncoder((mtlAppleRenderTarget_c *)initialTarget,
			MTLLoadActionClear, clearRGBA,
			MTLLoadActionClear, 1.0f,
			MTLLoadActionClear, 0);
		[pool drain];
	}

	virtual void beginRenderPass(mtlRenderTarget_i *target, bool clearColor, const float clearRGBA[4],
		bool clearDepth, float depthVal, bool clearStencil, u8 stencilVal)
	{
		NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
		openEncoder((mtlAppleRenderTarget_c *)target,
			clearColor ? MTLLoadActionClear : MTLLoadActionLoad, clearRGBA,
			clearDepth ? MTLLoadActionClear : MTLLoadActionLoad, depthVal,
			clearStencil ? MTLLoadActionClear : MTLLoadActionLoad, stencilVal);
		[pool drain];
	}

	virtual void clearActiveDepthStencil(bool clearDepth, bool clearStencil, float depthVal, u8 stencilVal) {
		if (!clearDepth && !clearStencil) return;
		NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
		const float zero[4] = { 0.f, 0.f, 0.f, 0.f };
		openEncoder(activeTarget,
			MTLLoadActionLoad, zero,
			clearDepth ? MTLLoadActionClear : MTLLoadActionLoad, depthVal,
			clearStencil ? MTLLoadActionClear : MTLLoadActionLoad, stencilVal);
		[pool drain];
	}

	virtual void endFrameAndPresent() {
		NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
		endCurrentEncoder();
		if (curCmdBuf) {
			if (curDrawable) {
				[curCmdBuf presentDrawable:curDrawable];
			}
			[curCmdBuf commit];
			[curCmdBuf waitUntilCompleted];
			[curCmdBuf release];
			curCmdBuf = nil;
		}
		if (curDrawable) {
			[curDrawable release];
			curDrawable = nil;
		}
		[pool drain];
	}

	virtual void setViewport(u32 w, u32 h, float minDepth, float maxDepth) {
		MTLViewport vp;
		vp.originX = 0.0;
		vp.originY = 0.0;
		vp.width = (double)(w ? w : 1);
		vp.height = (double)(h ? h : 1);
		vp.znear = (double)minDepth;
		vp.zfar = (double)maxDepth;
		lastViewport = vp;
		hasLastViewport = true;
		if (curEncoder) {
			[curEncoder setViewport:vp];
		}
	}

	virtual bool setRenderPipeline(const mtlPipelineKey_s &key) {
		if (curEncoder == nil) return true;
		if (ensureShaderLibLoaded(key.perm.shaderType)) return true;

		u8 wmask = 0;
		if (key.colorMask[0]) wmask |= (u8)MTLColorWriteMaskRed;
		if (key.colorMask[1]) wmask |= (u8)MTLColorWriteMaskGreen;
		if (key.colorMask[2]) wmask |= (u8)MTLColorWriteMaskBlue;
		if (key.colorMask[3]) wmask |= (u8)MTLColorWriteMaskAlpha;

		for (u32 i = 0; i < psoCache.size(); i++) {
			const mtlApplePipelineEntry_s &e = psoCache[i];
			if (e.shaderType == key.perm.shaderType &&
				e.vertexLayout == key.vertexLayout &&
				e.colorFormat == key.colorFormat &&
				e.hasDepthStencil == key.hasDepthStencil &&
				e.blendSrc == key.blend.src &&
				e.blendDst == key.blend.dst &&
				e.writeMask == wmask)
			{
				[curEncoder setRenderPipelineState:e.pso];
				return false;
			}
		}

		NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
		const mtlAppleShaderLib_s &lib = shaderLibs[key.perm.shaderType];
		MTLRenderPipelineDescriptor *pd = [[MTLRenderPipelineDescriptor alloc] init];
		pd.vertexFunction = lib.vsFunc;
		pd.fragmentFunction = lib.fsFunc;
		pd.vertexDescriptor = buildVertexDescriptor(key.vertexLayout);
		pd.colorAttachments[0].pixelFormat = MTL_ToNativePixelFormat(key.colorFormat);
		pd.colorAttachments[0].writeMask = (MTLColorWriteMask)wmask;
		if (key.blend.isNonZero()) {
			pd.colorAttachments[0].blendingEnabled = YES;
			pd.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
			pd.colorAttachments[0].alphaBlendOperation = MTLBlendOperationAdd;
			pd.colorAttachments[0].sourceRGBBlendFactor = MTL_MapBlendColor(key.blend.src);
			pd.colorAttachments[0].destinationRGBBlendFactor = MTL_MapBlendColor(key.blend.dst);
			pd.colorAttachments[0].sourceAlphaBlendFactor = MTL_MapBlendAlpha(key.blend.src);
			pd.colorAttachments[0].destinationAlphaBlendFactor = MTL_MapBlendAlpha(key.blend.dst);
		} else {
			pd.colorAttachments[0].blendingEnabled = NO;
		}
		if (key.hasDepthStencil) {
			pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
			pd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
		}

		NSError *err = nil;
		id<MTLRenderPipelineState> pso = [device newRenderPipelineStateWithDescriptor:pd error:&err];
		[pd release];
		if (pso == nil) {
			if (core && err) {
				core->RedWarning("mtlAppleDevice_c: newRenderPipelineState failed: %s\n",
					[[err localizedDescription] UTF8String]);
			}
			[pool drain];
			return true;
		}

		mtlApplePipelineEntry_s entry;
		entry.shaderType = key.perm.shaderType;
		entry.vertexLayout = key.vertexLayout;
		entry.colorFormat = key.colorFormat;
		entry.hasDepthStencil = key.hasDepthStencil;
		entry.blendSrc = key.blend.src;
		entry.blendDst = key.blend.dst;
		entry.writeMask = wmask;
		entry.pso = pso;
		psoCache.push_back(entry);

		[curEncoder setRenderPipelineState:pso];
		[pool drain];
		return false;
	}

	virtual void setDepthStencilState(const mtlDepthStencilKey_s &key) {
		if (curEncoder == nil) return;
		for (u32 i = 0; i < dsCache.size(); i++) {
			const mtlDepthStencilKey_s &k = dsCache[i].key;
			if (k.depthEnable == key.depthEnable && k.depthWrite == key.depthWrite &&
				k.depthFunc == key.depthFunc && k.stencilEnable == key.stencilEnable &&
				k.stencilFunc == key.stencilFunc && k.stencilZFailOp == key.stencilZFailOp)
			{
				[curEncoder setDepthStencilState:dsCache[i].dss];
				[curEncoder setStencilReferenceValue:0];
				return;
			}
		}

		MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
		dd.depthCompareFunction = key.depthEnable ? MTL_ToNativeCompare(key.depthFunc) : MTLCompareFunctionAlways;
		dd.depthWriteEnabled = (key.depthEnable && key.depthWrite) ? YES : NO;
		if (key.stencilEnable) {
			MTLStencilDescriptor *st = [[MTLStencilDescriptor alloc] init];
			st.stencilCompareFunction = MTL_ToNativeCompare(key.stencilFunc);
			st.stencilFailureOperation = MTLStencilOperationKeep;
			st.depthFailureOperation = MTL_ToNativeStencilOp(key.stencilZFailOp);
			st.depthStencilPassOperation = MTLStencilOperationKeep;
			st.readMask = 0xFF;
			st.writeMask = 0xFF;
			dd.frontFaceStencil = st;
			dd.backFaceStencil = st;
			[st release];
		}
		id<MTLDepthStencilState> dss = [device newDepthStencilStateWithDescriptor:dd];
		[dd release];
		if (dss) {
			mtlAppleDSEntry_s e;
			e.key = key;
			e.dss = dss;
			dsCache.push_back(e);
			[curEncoder setDepthStencilState:dss];
			[curEncoder setStencilReferenceValue:0];
		}
	}

	virtual void setRasterState(const mtlRasterKey_s &key) {
		if (curEncoder == nil) return;
		[curEncoder setTriangleFillMode:(key.fillMode == MTL_FILL_WIREFRAME) ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];
		MTLCullMode cm = MTLCullModeFront;
		if (key.cullType == CT_TWO_SIDED) cm = MTLCullModeNone;
		else if (key.cullType == CT_BACK_SIDED) cm = MTLCullModeBack;
		[curEncoder setCullMode:cm];
		[curEncoder setDepthBias:key.depthBiasUnits slopeScale:key.depthBiasSlope clamp:0.0f];
	}

	virtual void setUniforms(const rbUniformBuffer_s &inU, const rbShaderPermutation_s &perm) {
		if (curEncoder == nil) return;
		rbUniformBuffer_s u = inU;
		u.permFlags[0] = perm.flags;
		u.permFlags[1] = (u32)perm.reliefMappingMode;
		u.permFlags[2] = (u32)perm.cubeMapMode;
		u.permFlags[3] = (u32)perm.postProcessMode;
		[curEncoder setVertexBytes:&u length:sizeof(u) atIndex:1];
		[curEncoder setFragmentBytes:&u length:sizeof(u) atIndex:1];
	}

	virtual void setFragmentTextures(mtlTexture_i *const textures[RB_NUM_TEXSLOTS]) {
		if (curEncoder == nil) return;
		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			const mtlAppleTexture_c *t = (const mtlAppleTexture_c *)textures[i];
			[curEncoder setFragmentTexture:(t ? t->tex : nil) atIndex:i];
		}
	}

	id<MTLSamplerState> pickSampler(mtlSamplerKind_e k) const {
		if (k == MTL_SAMP_LINEAR_CLAMP) return sampLinearClamp;
		if (k == MTL_SAMP_POINT_CLAMP) return sampPointClamp;
		return sampLinearWrap;
	}

	virtual void setFragmentSamplers(mtlSamplerKind_e s0, mtlSamplerKind_e s1, mtlSamplerKind_e s2) {
		if (curEncoder == nil) return;
		[curEncoder setFragmentSamplerState:pickSampler(s0) atIndex:0];
		[curEncoder setFragmentSamplerState:pickSampler(s1) atIndex:1];
		[curEncoder setFragmentSamplerState:pickSampler(s2) atIndex:2];
	}

	virtual void drawIndexed(mtlPrimitive_e prim, const mtlBuffer_i *vb, const void *cpuVerts, u32 vertBytes, u32 vertStride,
		const mtlBuffer_i *ib, const void *cpuIndices, u32 indexBytes, bool index32Bit, u32 numIndices)
	{
		(void)vertStride;
		if (curEncoder == nil || numIndices == 0) return;

		id<MTLBuffer> mtlVB = nil;
		u32 vbOfs = 0;
		if (vb) {
			mtlVB = ((const mtlAppleBuffer_c *)vb)->buf;
		} else {
			mtlVB = allocTransientSlice(cpuVerts, vertBytes, &vbOfs);
		}

		id<MTLBuffer> mtlIB = nil;
		u32 ibOfs = 0;
		if (ib) {
			mtlIB = ((const mtlAppleBuffer_c *)ib)->buf;
		} else {
			mtlIB = allocTransientSlice(cpuIndices, indexBytes, &ibOfs);
		}
		if (mtlVB == nil || mtlIB == nil) return;

		[curEncoder setVertexBuffer:mtlVB offset:vbOfs atIndex:0];
		MTLPrimitiveType pt = (prim == MTL_PRIM_LINES) ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle;
		MTLIndexType it = index32Bit ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16;
		[curEncoder drawIndexedPrimitives:pt indexCount:numIndices indexType:it indexBuffer:mtlIB indexBufferOffset:ibOfs];
	}

	virtual void drawPrimitives(mtlPrimitive_e prim, const void *cpuVerts, u32 vertBytes, u32 vertStride, u32 numVerts) {
		(void)vertStride;
		if (curEncoder == nil || numVerts == 0) return;
		u32 vbOfs = 0;
		id<MTLBuffer> mtlVB = allocTransientSlice(cpuVerts, vertBytes, &vbOfs);
		if (mtlVB == nil) return;
		[curEncoder setVertexBuffer:mtlVB offset:vbOfs atIndex:0];
		MTLPrimitiveType pt = (prim == MTL_PRIM_LINES) ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle;
		[curEncoder drawPrimitives:pt vertexStart:0 vertexCount:numVerts];
	}

	virtual mtlBuffer_i *createStaticBuffer(const void *data, u32 numBytes, bool isIndexBuffer) {
		(void)isIndexBuffer;
		if (device == nil || data == 0 || numBytes == 0) return 0;
		id<MTLBuffer> b = [device newBufferWithBytes:data length:numBytes options:MTLResourceStorageModeShared];
		if (b == nil) return 0;
		return new mtlAppleBuffer_c(b, numBytes);
	}

	virtual void destroyBuffer(mtlBuffer_i *buf) {
		delete buf;
	}

	virtual mtlTexture_i *createTexture2DRGBA(const byte *rgba, u32 w, u32 h) {
		if (device == nil || rgba == 0 || w == 0 || h == 0) return 0;
		arraySTD_c<byte> mipBytes;
		arraySTD_c<rbMipLevel_s> mipDescs;
		RB_BuildMipChainRGBA(rgba, w, h, mipBytes, mipDescs, false);

		MTLTextureDescriptor *td = [MTLTextureDescriptor
			texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
			width:w height:h mipmapped:(mipDescs.size() > 1 ? YES : NO)];
		td.mipmapLevelCount = mipDescs.size();
		td.storageMode = MTLStorageModeManaged;
		td.usage = MTLTextureUsageShaderRead;

		id<MTLTexture> tex = [device newTextureWithDescriptor:td];
		if (tex == nil) return 0;

		for (u32 i = 0; i < mipDescs.size(); i++) {
			const rbMipLevel_s &m = mipDescs[i];
			MTLRegion r = MTLRegionMake2D(0, 0, m.width, m.height);
			[tex replaceRegion:r mipmapLevel:i withBytes:(mipBytes.getArray() + m.byteOffset) bytesPerRow:(m.width * 4)];
		}
		return new mtlAppleTexture_c(tex, w, h, false, true);
	}

	virtual mtlTexture_i *createCubeMapRGBA(const imageData_s *faces6) {
		if (device == nil || faces6 == 0 || faces6[0].w == 0) return 0;
		const u32 edge = faces6[0].w;
		const u32 mipCount = RB_CalcMipLevelCount(edge, edge);

		MTLTextureDescriptor *td = [MTLTextureDescriptor
			textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
			size:edge mipmapped:(mipCount > 1 ? YES : NO)];
		td.mipmapLevelCount = mipCount;
		td.storageMode = MTLStorageModeManaged;
		td.usage = MTLTextureUsageShaderRead;

		id<MTLTexture> tex = [device newTextureWithDescriptor:td];
		if (tex == nil) return 0;

		for (u32 face = 0; face < 6; face++) {
			arraySTD_c<byte> mipBytes;
			arraySTD_c<rbMipLevel_s> mipDescs;
			RB_BuildMipChainRGBA(faces6[face].pic, faces6[face].w, faces6[face].h, mipBytes, mipDescs, false);
			for (u32 level = 0; level < mipCount; level++) {
				const u32 cl = (level < mipDescs.size()) ? level : (mipDescs.size() - 1);
				const rbMipLevel_s &m = mipDescs[cl];
				MTLRegion r = MTLRegionMake2D(0, 0, m.width, m.height);
				[tex replaceRegion:r mipmapLevel:level slice:face
					withBytes:(mipBytes.getArray() + m.byteOffset)
					bytesPerRow:(m.width * 4)
					bytesPerImage:m.byteSize];
			}
		}
		return new mtlAppleTexture_c(tex, edge, edge, true, true);
	}

	virtual bool readTexture2DRGBA(mtlTexture_i *tex, byte *outRGBA) {
		if (tex == 0 || outRGBA == 0) return true;
		mtlAppleTexture_c *at = (mtlAppleTexture_c *)tex;
		if (at->tex == nil || at->w == 0 || at->h == 0) return true;
		MTLRegion r = MTLRegionMake2D(0, 0, at->w, at->h);
		[at->tex getBytes:outRGBA bytesPerRow:(at->w * 4) fromRegion:r mipmapLevel:0];
		return false;
	}

	virtual void destroyTexture(mtlTexture_i *tex) {
		delete tex;
	}

	virtual mtlRenderTarget_i *createRenderTarget(u32 w, u32 h, mtlPixelFormat_e fmt, bool withDepthStencil) {
		if (device == nil || w == 0 || h == 0) return 0;
		MTLTextureDescriptor *cd = [MTLTextureDescriptor
			texture2DDescriptorWithPixelFormat:MTL_ToNativePixelFormat(fmt)
			width:w height:h mipmapped:NO];
		cd.storageMode = MTLStorageModePrivate;
		cd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		id<MTLTexture> ctex = [device newTextureWithDescriptor:cd];
		if (ctex == nil) return 0;

		id<MTLTexture> dstex = nil;
		if (withDepthStencil) {
			MTLTextureDescriptor *dd = [MTLTextureDescriptor
				texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float_Stencil8
				width:w height:h mipmapped:NO];
			dd.storageMode = MTLStorageModePrivate;
			dd.usage = MTLTextureUsageRenderTarget;
			dstex = [device newTextureWithDescriptor:dd];
			if (dstex == nil) {
				[ctex release];
				return 0;
			}
		}

		mtlAppleRenderTarget_c *rt = new mtlAppleRenderTarget_c();
		rt->colorTex = ctex;
		rt->dsTex = dstex;
		rt->colorWrapper = new mtlAppleTexture_c(ctex, w, h, false, false);
		rt->fmt = fmt;
		rt->w = w;
		rt->h = h;
		return rt;
	}

	virtual void destroyRenderTarget(mtlRenderTarget_i *rt) {
		delete rt;
	}

	virtual mtlOcclusionQuery_i *createOcclusionQuery() {
		if (visResultBuffer == nil) return 0;
		const u32 ofs = nextVisSlotOffset;
		nextVisSlotOffset = (nextVisSlotOffset + 8u) & 65528u;
		return new mtlAppleOcclusionQuery_c(visResultBuffer, ofs);
	}

	virtual void destroyOcclusionQuery(mtlOcclusionQuery_i *q) {
		delete q;
	}

	virtual void beginOcclusionQuery(mtlOcclusionQuery_i *q) {
		if (curEncoder == nil || q == 0) return;
		mtlAppleOcclusionQuery_c *aq = (mtlAppleOcclusionQuery_c *)q;
		[curEncoder setVisibilityResultMode:MTLVisibilityResultModeCounting offset:aq->byteOffset];
	}

	virtual void endOcclusionQuery(mtlOcclusionQuery_i *q) {
		(void)q;
		if (curEncoder == nil) return;
		[curEncoder setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
	}

	virtual byte *readBackBufferRGB(u32 maxW, u32 maxH, u32 *outW, u32 *outH) {
		if (curDrawable == nil || curDrawable.texture == nil) return 0;
		endCurrentEncoder();
		if (curCmdBuf) {
			[curCmdBuf commit];
			[curCmdBuf waitUntilCompleted];
			[curCmdBuf release];
			curCmdBuf = [[cmdQueue commandBuffer] retain];
		}

		id<MTLTexture> bb = curDrawable.texture;
		const u32 w = (maxW <= (u32)bb.width) ? maxW : (u32)bb.width;
		const u32 h = (maxH <= (u32)bb.height) ? maxH : (u32)bb.height;
		if (w == 0 || h == 0) return 0;

		arraySTD_c<byte> bgra;
		bgra.resize(w * h * 4);
		MTLRegion r = MTLRegionMake2D(0, 0, w, h);
		[bb getBytes:bgra.getArray() bytesPerRow:(w * 4) fromRegion:r mipmapLevel:0];

		byte *rgb = RB_AllocBottomUpRGBFromTopDown32(bgra.getArray(), w * 4, w, h, true);
		if (outW) *outW = w;
		if (outH) *outH = h;
		return rgb;
	}
};

mtlDevice_i *MTL_CreateDevice(vfsAPI_s *vfs, coreAPI_s *core) {
	return new mtlAppleDevice_c(vfs, core);
}

void MTL_DestroyDevice(mtlDevice_i *dev) {
	delete dev;
}

#endif // __APPLE__
