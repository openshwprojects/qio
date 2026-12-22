/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// backEndVulkanAPI.cpp - Vulkan 1.0 renderer backend on unified backEndShared architecture
#include "vk_loader.h"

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

// Dynamic UBO stride: 1024 bytes (>= sizeof(rbUniformBuffer_s) == 960, multiple of 256 max Vulkan alignment)
#define VK_UNIFORM_SLOT_STRIDE 1024U
#define VK_MAX_DRAWS_PER_FRAME 16384U
#define VK_UNIFORM_ARENA_BYTES (VK_UNIFORM_SLOT_STRIDE * VK_MAX_DRAWS_PER_FRAME)
#define VK_DYN_GEOM_CHUNK_BYTES (4U * 1024U * 1024U)
#define VK_DESC_POOL_CHUNK_SETS 1024U

enum vkRenderPassFamily_e {
	VK_RPFAMILY_MAIN = 0,
	VK_RPFAMILY_POST = 1,
	VK_RPFAMILY_SHADOW = 2
};

enum vkVertLayoutKind_e {
	VK_VLAYOUT_3D = 0,
	VK_VLAYOUT_2D = 1,
	VK_VLAYOUT_SHADOW = 2
};

struct vkBufferObj_s {
	VkBuffer buf;
	VkDeviceMemory mem;
	VkDeviceSize size;
	byte *mapped;

	vkBufferObj_s() : buf(VK_NULL_HANDLE), mem(VK_NULL_HANDLE), size(0), mapped(0) {}
};

struct vkTextureObj_s {
	VkImage image;
	VkDeviceMemory mem;
	VkImageView view;
	VkFormat format;
	u32 w, h, mipLevels, arrayLayers;

	vkTextureObj_s() : image(VK_NULL_HANDLE), mem(VK_NULL_HANDLE), view(VK_NULL_HANDLE),
		format(VK_FORMAT_R8G8B8A8_UNORM), w(0), h(0), mipLevels(1), arrayLayers(1) {}
};

struct vkOffscreenTarget_s {
	vkTextureObj_s color;
	vkTextureObj_s depth;
	VkFramebuffer fb;
	VkImageLayout curColorLayout;
	u32 w, h;
	VkFormat colorFmt;
	bool hasDepth;

	vkOffscreenTarget_s() : fb(VK_NULL_HANDLE), curColorLayout(VK_IMAGE_LAYOUT_UNDEFINED),
		w(0), h(0), colorFmt(VK_FORMAT_R8G8B8A8_UNORM), hasDepth(false) {}
};

struct vkPipelineKey_s {
	u8 rpFamily;
	u8 shaderType;
	u8 vertLayout;
	u8 topology;
	u8 polygonMode;
	u8 cullMode;
	u8 depthTest;
	u8 depthWrite;
	u8 depthCompare;
	u8 stencilTest;
	u8 stencilCompare;
	u8 stencilDepthFailOp;
	u8 blendEnable;
	u8 srcBlend;
	u8 dstBlend;
	u8 colorWriteMask;

	bool equals(const vkPipelineKey_s &o) const {
		return memcmp(this, &o, sizeof(*this)) == 0;
	}
};

struct vkPipelineEntry_s {
	vkPipelineKey_s key;
	VkPipeline pipeline;
};

static const char *VK_GetSpirvBaseName(rbShaderType_e st) {
	switch (st) {
		case RB_SHADER_GENERIC:            return "genericShader";
		case RB_SHADER_PER_PIXEL_LIGHTING: return "perPixelLighting";
		case RB_SHADER_CUBEMAP:            return "cubeMapShader";
		case RB_SHADER_BLENDMAP:           return "blendMap";
		case RB_SHADER_2D:                 return "shader2D";
		case RB_SHADER_DEPTH_PASS:         return "depthPass";
		case RB_SHADER_SHOW_NORMALS:       return "showNormalColors";
		default:                           return "genericShader";
	}
}

static VkBlendFactor VK_MapBlendColor(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return VK_BLEND_FACTOR_ZERO;
		case BM_ONE:                 return VK_BLEND_FACTOR_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
		case BM_ONE_MINUS_DST_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
		case BM_ONE_MINUS_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		case BM_DST_COLOR:           return VK_BLEND_FACTOR_DST_COLOR;
		case BM_DST_ALPHA:           return VK_BLEND_FACTOR_DST_ALPHA;
		case BM_SRC_COLOR:           return VK_BLEND_FACTOR_SRC_COLOR;
		case BM_SRC_ALPHA:           return VK_BLEND_FACTOR_SRC_ALPHA;
		case BM_SRC_ALPHA_SATURATE:  return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
		default:                     return VK_BLEND_FACTOR_ONE;
	}
}

static VkBlendFactor VK_MapBlendAlpha(u16 bm) {
	switch (bm) {
		case BM_ZERO:                return VK_BLEND_FACTOR_ZERO;
		case BM_ONE:                 return VK_BLEND_FACTOR_ONE;
		case BM_ONE_MINUS_SRC_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case BM_ONE_MINUS_DST_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		case BM_ONE_MINUS_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case BM_ONE_MINUS_DST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		case BM_DST_COLOR:           return VK_BLEND_FACTOR_DST_ALPHA;
		case BM_DST_ALPHA:           return VK_BLEND_FACTOR_DST_ALPHA;
		case BM_SRC_COLOR:           return VK_BLEND_FACTOR_SRC_ALPHA;
		case BM_SRC_ALPHA:           return VK_BLEND_FACTOR_SRC_ALPHA;
		case BM_SRC_ALPHA_SATURATE:  return VK_BLEND_FACTOR_ONE;
		default:                     return VK_BLEND_FACTOR_ONE;
	}
}

class rbVulkan_c;

class vkOcclusionQuery_c : public occlusionQueryAPI_i {
	VkQueryPool pool;
	rbVulkan_c *owner;
	bool hasRecordedResult;
	mutable u32 lastResult;
public:
	vkOcclusionQuery_c(rbVulkan_c *inOwner);
	virtual ~vkOcclusionQuery_c();
	bool initQuery();
	virtual bool isResultAvailable() const;
	virtual u32 getNumSamplesPassed() const;
	virtual void assignSphereQuery(const vec3_c &center, float radius);
	virtual u32 getPreviousResult() const { return lastResult; }
	virtual u32 waitForLatestResult() const;
};

class rbVulkan_c : public rbAPI_i {
	friend class vkOcclusionQuery_c;

	rbSharedState_c st;
#ifdef _WIN32
	HWND hWnd;
#endif
	u32 winWidth, winHeight;
	bool backendInitialized;
	bool inFrameRecording;
	bool inRenderPass;
	bool imageWaitPending;
	bool bDrawingShadowVolumes;
	bool stencilTestEnabled;
	bool fillModeNonSolidSupported;
	VkPolygonMode curPolygonMode;
	vkRenderPassFamily_e activeRpFamily;
	u32 activeRpW, activeRpH;
	str gpuInfoString;

	VkInstance instance;
	VkPhysicalDevice physDev;
	VkDevice device;
	VkQueue graphicsQueue;
	u32 graphicsQueueFamily;
	VkPhysicalDeviceMemoryProperties memProps;

	VkSurfaceKHR surface;
	VkSwapchainKHR swapchain;
	VkFormat swapFormat;
	VkFormat depthFormat;
	arraySTD_c<VkImage> swapImages;
	arraySTD_c<VkImageView> swapViews;
	arraySTD_c<VkFramebuffer> swapFramebuffers;
	vkTextureObj_s mainDepth;
	u32 curImageIndex;
	u32 lastPresentedImageIndex;
	bool swapTransferSrcSupported;

	VkRenderPass mainRpClear;
	VkRenderPass mainRpLoad;
	VkRenderPass postRpClear;
	VkRenderPass shadowRpClear;

	VkCommandPool frameCmdPool;
	VkCommandPool uploadCmdPool;
	VkCommandBuffer frameCmdBuf;
	VkSemaphore imageAvailableSem;
	VkSemaphore renderFinishedSem;
	VkFence frameFence;

	VkDescriptorSetLayout descSetLayout;
	VkPipelineLayout pipelineLayout;
	VkSampler sampLinearWrap;
	VkSampler sampLinearClamp;
	VkSampler sampPointClamp;

	vkTextureObj_s *whiteTex2D;
	vkTextureObj_s *whiteTexCube;

	vkBufferObj_s uniformArena;
	u32 uniformDrawCursor;

	arraySTD_c<vkBufferObj_s> dynGeomChunks;
	u32 curGeomChunk;
	u32 curGeomOffset;

	arraySTD_c<VkDescriptorPool> descPools;
	u32 curDescPoolIdx;
	u32 curDescPoolUsed;
	VkDescriptorSet lastDescSet;
	VkImageView lastBoundViews[RB_NUM_TEXSLOTS];
	VkSampler lastBoundSamplers[RB_NUM_TEXSLOTS];

	VkShaderModule vsModules[RB_NUM_SHADER_TYPES];
	VkShaderModule fsModules[RB_NUM_SHADER_TYPES];
	arraySTD_c<vkPipelineEntry_s> pipelineCache;

	vkOffscreenTarget_s sunShadowRT[3];
	vkOffscreenTarget_s spotShadowRT;
	vkOffscreenTarget_s pointShadowRT[6];
	vkOffscreenTarget_s screenRT;
	vkOffscreenTarget_s screenRT2;
	vkOffscreenTarget_s quarterRT;

	rVertexBuffer_c stageVerts;
	rVertexBuffer_c deformVerts;
	rIndexBuffer_c deformIndices;
	rVertexBuffer_c procVerts;
	rIndexBuffer_c procIndices;
	arraySTD_c<rVert_c> procLines;

public:
	rbVulkan_c() {
#ifdef _WIN32
		hWnd = 0;
#endif
		winWidth = 640;
		winHeight = 480;
		backendInitialized = false;
		inFrameRecording = false;
		inRenderPass = false;
		imageWaitPending = false;
		bDrawingShadowVolumes = false;
		stencilTestEnabled = false;
		fillModeNonSolidSupported = false;
		curPolygonMode = VK_POLYGON_MODE_FILL;
		activeRpFamily = VK_RPFAMILY_MAIN;
		activeRpW = 640;
		activeRpH = 480;
		instance = 0;
		physDev = 0;
		device = 0;
		graphicsQueue = 0;
		graphicsQueueFamily = 0;
		surface = VK_NULL_HANDLE;
		swapchain = VK_NULL_HANDLE;
		swapFormat = VK_FORMAT_B8G8R8A8_UNORM;
		depthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
		curImageIndex = 0;
		lastPresentedImageIndex = 0;
		swapTransferSrcSupported = false;
		mainRpClear = VK_NULL_HANDLE;
		mainRpLoad = VK_NULL_HANDLE;
		postRpClear = VK_NULL_HANDLE;
		shadowRpClear = VK_NULL_HANDLE;
		frameCmdPool = VK_NULL_HANDLE;
		uploadCmdPool = VK_NULL_HANDLE;
		frameCmdBuf = 0;
		imageAvailableSem = VK_NULL_HANDLE;
		renderFinishedSem = VK_NULL_HANDLE;
		frameFence = VK_NULL_HANDLE;
		descSetLayout = VK_NULL_HANDLE;
		pipelineLayout = VK_NULL_HANDLE;
		sampLinearWrap = VK_NULL_HANDLE;
		sampLinearClamp = VK_NULL_HANDLE;
		sampPointClamp = VK_NULL_HANDLE;
		whiteTex2D = 0;
		whiteTexCube = 0;
		uniformDrawCursor = 0;
		curGeomChunk = 0;
		curGeomOffset = 0;
		curDescPoolIdx = 0;
		curDescPoolUsed = 0;
		lastDescSet = VK_NULL_HANDLE;
		memset(lastBoundViews, 0, sizeof(lastBoundViews));
		memset(lastBoundSamplers, 0, sizeof(lastBoundSamplers));
		memset(vsModules, 0, sizeof(vsModules));
		memset(fsModules, 0, sizeof(fsModules));
	}

	virtual backEndType_e getType() const {
		return BET_VULKAN;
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

	bool findMemoryType(u32 typeFilter, VkFlags reqProps, u32 &outIndex) const {
		for (u32 i = 0; i < memProps.memoryTypeCount; i++) {
			if ((typeFilter & (1u << i)) && ((memProps.memoryTypes[i].propertyFlags & reqProps) == reqProps)) {
				outIndex = i;
				return false;
			}
		}
		return true;
	}

	bool createBufferObj(VkDeviceSize bytes, VkFlags usage, VkFlags memFlags, vkBufferObj_s &out, bool mapPersistent) {
		out = vkBufferObj_s();
		if (device == 0 || bytes == 0) return true;

		VkBufferCreateInfo bci;
		memset(&bci, 0, sizeof(bci));
		bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bci.size = bytes;
		bci.usage = usage;
		bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		if (vkd.CreateBuffer(device, &bci, 0, &out.buf) != VK_SUCCESS) {
			return true;
		}
		VkMemoryRequirements mr;
		vkd.GetBufferMemoryRequirements(device, out.buf, &mr);
		u32 memIdx = 0;
		if (findMemoryType(mr.memoryTypeBits, memFlags, memIdx)) {
			vkd.DestroyBuffer(device, out.buf, 0);
			out.buf = VK_NULL_HANDLE;
			return true;
		}
		VkMemoryAllocateInfo mai;
		memset(&mai, 0, sizeof(mai));
		mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		mai.allocationSize = mr.size;
		mai.memoryTypeIndex = memIdx;
		if (vkd.AllocateMemory(device, &mai, 0, &out.mem) != VK_SUCCESS) {
			vkd.DestroyBuffer(device, out.buf, 0);
			out.buf = VK_NULL_HANDLE;
			return true;
		}
		vkd.BindBufferMemory(device, out.buf, out.mem, 0);
		out.size = bytes;
		if (mapPersistent) {
			void *ptr = 0;
			if (vkd.MapMemory(device, out.mem, 0, bytes, 0, &ptr) != VK_SUCCESS || ptr == 0) {
				destroyBufferObj(out);
				return true;
			}
			out.mapped = (byte *)ptr;
		}
		return false;
	}

	void destroyBufferObj(vkBufferObj_s &b) {
		if (device == 0) return;
		if (b.mapped && b.mem != VK_NULL_HANDLE) {
			vkd.UnmapMemory(device, b.mem);
			b.mapped = 0;
		}
		if (b.buf != VK_NULL_HANDLE) {
			vkd.DestroyBuffer(device, b.buf, 0);
			b.buf = VK_NULL_HANDLE;
		}
		if (b.mem != VK_NULL_HANDLE) {
			vkd.FreeMemory(device, b.mem, 0);
			b.mem = VK_NULL_HANDLE;
		}
		b.size = 0;
	}

	VkCommandBuffer beginSingleTimeCommands() {
		VkCommandBufferAllocateInfo ai;
		memset(&ai, 0, sizeof(ai));
		ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		ai.commandPool = uploadCmdPool;
		ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		ai.commandBufferCount = 1;
		VkCommandBuffer cb = 0;
		if (vkd.AllocateCommandBuffers(device, &ai, &cb) != VK_SUCCESS) {
			return 0;
		}
		VkCommandBufferBeginInfo bi;
		memset(&bi, 0, sizeof(bi));
		bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkd.BeginCommandBuffer(cb, &bi);
		return cb;
	}

	void endSingleTimeCommands(VkCommandBuffer cb) {
		if (cb == 0) return;
		vkd.EndCommandBuffer(cb);
		VkSubmitInfo si;
		memset(&si, 0, sizeof(si));
		si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		si.commandBufferCount = 1;
		si.pCommandBuffers = &cb;
		vkd.QueueSubmit(graphicsQueue, 1, &si, VK_NULL_HANDLE);
		vkd.QueueWaitIdle(graphicsQueue);
		vkd.FreeCommandBuffers(device, uploadCmdPool, 1, &cb);
	}

	void recordImageBarrier(VkCommandBuffer cb, VkImage img, VkFlags aspect, u32 mipLevels, u32 layers,
		VkImageLayout oldLayout, VkImageLayout newLayout,
		VkFlags srcAccess, VkFlags dstAccess, VkFlags srcStage, VkFlags dstStage)
	{
		VkImageMemoryBarrier b;
		memset(&b, 0, sizeof(b));
		b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		b.srcAccessMask = srcAccess;
		b.dstAccessMask = dstAccess;
		b.oldLayout = oldLayout;
		b.newLayout = newLayout;
		b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		b.image = img;
		b.subresourceRange.aspectMask = aspect;
		b.subresourceRange.baseMipLevel = 0;
		b.subresourceRange.levelCount = mipLevels;
		b.subresourceRange.baseArrayLayer = 0;
		b.subresourceRange.layerCount = layers;
		vkd.CmdPipelineBarrier(cb, srcStage, dstStage, 0, 0, 0, 0, 0, 1, &b);
	}

	bool createImageObj(u32 w, u32 h, u32 mipLevels, u32 layers, VkFormat fmt, VkFlags imgFlags,
		VkFlags usage, VkFlags aspect, VkImageViewType viewType, vkTextureObj_s &out)
	{
		out = vkTextureObj_s();
		VkImageCreateInfo ici;
		memset(&ici, 0, sizeof(ici));
		ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		ici.flags = imgFlags;
		ici.imageType = VK_IMAGE_TYPE_2D;
		ici.format = fmt;
		ici.extent.width = w;
		ici.extent.height = h;
		ici.extent.depth = 1;
		ici.mipLevels = mipLevels;
		ici.arrayLayers = layers;
		ici.samples = VK_SAMPLE_COUNT_1_BIT;
		ici.tiling = VK_IMAGE_TILING_OPTIMAL;
		ici.usage = usage;
		ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		if (vkd.CreateImage(device, &ici, 0, &out.image) != VK_SUCCESS) {
			return true;
		}
		VkMemoryRequirements mr;
		vkd.GetImageMemoryRequirements(device, out.image, &mr);
		u32 memIdx = 0;
		if (findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memIdx)) {
			vkd.DestroyImage(device, out.image, 0);
			out.image = VK_NULL_HANDLE;
			return true;
		}
		VkMemoryAllocateInfo mai;
		memset(&mai, 0, sizeof(mai));
		mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		mai.allocationSize = mr.size;
		mai.memoryTypeIndex = memIdx;
		if (vkd.AllocateMemory(device, &mai, 0, &out.mem) != VK_SUCCESS) {
			vkd.DestroyImage(device, out.image, 0);
			out.image = VK_NULL_HANDLE;
			return true;
		}
		vkd.BindImageMemory(device, out.image, out.mem, 0);

		VkImageViewCreateInfo ivci;
		memset(&ivci, 0, sizeof(ivci));
		ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		ivci.image = out.image;
		ivci.viewType = viewType;
		ivci.format = fmt;
		ivci.subresourceRange.aspectMask = aspect;
		ivci.subresourceRange.baseMipLevel = 0;
		ivci.subresourceRange.levelCount = mipLevels;
		ivci.subresourceRange.baseArrayLayer = 0;
		ivci.subresourceRange.layerCount = layers;
		if (vkd.CreateImageView(device, &ivci, 0, &out.view) != VK_SUCCESS) {
			destroyTextureObj(out);
			return true;
		}
		out.format = fmt;
		out.w = w;
		out.h = h;
		out.mipLevels = mipLevels;
		out.arrayLayers = layers;
		return false;
	}

	void destroyTextureObj(vkTextureObj_s &t) {
		if (device == 0) return;
		if (t.view != VK_NULL_HANDLE) {
			vkd.DestroyImageView(device, t.view, 0);
			t.view = VK_NULL_HANDLE;
		}
		if (t.image != VK_NULL_HANDLE) {
			vkd.DestroyImage(device, t.image, 0);
			t.image = VK_NULL_HANDLE;
		}
		if (t.mem != VK_NULL_HANDLE) {
			vkd.FreeMemory(device, t.mem, 0);
			t.mem = VK_NULL_HANDLE;
		}
	}

	vkTextureObj_s *uploadMipmapped2D(const byte *rgba, u32 w, u32 h) {
		if (device == 0 || rgba == 0 || w == 0 || h == 0) return 0;
		arraySTD_c<byte> mipBytes;
		arraySTD_c<rbMipLevel_s> mipDescs;
		RB_BuildMipChainRGBA(rgba, w, h, mipBytes, mipDescs, false);

		vkBufferObj_s staging;
		if (createBufferObj(mipBytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging, true)) {
			return 0;
		}
		memcpy(staging.mapped, mipBytes.getArray(), mipBytes.size());

		vkTextureObj_s *tex = new vkTextureObj_s();
		if (createImageObj(w, h, mipDescs.size(), 1, VK_FORMAT_R8G8B8A8_UNORM, 0,
			VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, *tex)) {
			destroyBufferObj(staging);
			delete tex;
			return 0;
		}

		VkCommandBuffer cb = beginSingleTimeCommands();
		recordImageBarrier(cb, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, mipDescs.size(), 1,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			0, VK_ACCESS_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

		arraySTD_c<VkBufferImageCopy> regions;
		regions.resize(mipDescs.size());
		for (u32 i = 0; i < mipDescs.size(); i++) {
			memset(&regions[i], 0, sizeof(VkBufferImageCopy));
			regions[i].bufferOffset = mipDescs[i].byteOffset;
			regions[i].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			regions[i].imageSubresource.mipLevel = i;
			regions[i].imageSubresource.baseArrayLayer = 0;
			regions[i].imageSubresource.layerCount = 1;
			regions[i].imageExtent.width = mipDescs[i].width;
			regions[i].imageExtent.height = mipDescs[i].height;
			regions[i].imageExtent.depth = 1;
		}
		vkd.CmdCopyBufferToImage(cb, staging.buf, tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, regions.size(), regions.getArray());

		recordImageBarrier(cb, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, mipDescs.size(), 1,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
		endSingleTimeCommands(cb);
		destroyBufferObj(staging);
		return tex;
	}

	vkTextureObj_s *uploadMipmappedCube(const imageData_s *faces) {
		if (device == 0 || faces == 0 || faces[0].w == 0) return 0;
		const u32 edge = faces[0].w;
		const u32 mipCount = RB_CalcMipLevelCount(edge, edge);

		arraySTD_c<byte> allBytes;
		arraySTD_c<VkBufferImageCopy> regions;
		arraySTD_c<byte> faceBytes;
		arraySTD_c<rbMipLevel_s> faceDescs;

		for (u32 face = 0; face < 6; face++) {
			RB_BuildMipChainRGBA(faces[face].pic, faces[face].w, faces[face].h, faceBytes, faceDescs, false);
			const u32 baseOffset = allBytes.size();
			allBytes.resize(baseOffset + faceBytes.size());
			memcpy(allBytes.getArray() + baseOffset, faceBytes.getArray(), faceBytes.size());

			for (u32 level = 0; level < mipCount && level < faceDescs.size(); level++) {
				VkBufferImageCopy r;
				memset(&r, 0, sizeof(r));
				r.bufferOffset = baseOffset + faceDescs[level].byteOffset;
				r.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
				r.imageSubresource.mipLevel = level;
				r.imageSubresource.baseArrayLayer = face;
				r.imageSubresource.layerCount = 1;
				r.imageExtent.width = faceDescs[level].width;
				r.imageExtent.height = faceDescs[level].height;
				r.imageExtent.depth = 1;
				regions.push_back(r);
			}
		}

		vkBufferObj_s staging;
		if (createBufferObj(allBytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging, true)) {
			return 0;
		}
		memcpy(staging.mapped, allBytes.getArray(), allBytes.size());

		vkTextureObj_s *cube = new vkTextureObj_s();
		if (createImageObj(edge, edge, mipCount, 6, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
			VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_CUBE, *cube)) {
			destroyBufferObj(staging);
			delete cube;
			return 0;
		}

		VkCommandBuffer cb = beginSingleTimeCommands();
		recordImageBarrier(cb, cube->image, VK_IMAGE_ASPECT_COLOR_BIT, mipCount, 6,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			0, VK_ACCESS_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
		vkd.CmdCopyBufferToImage(cb, staging.buf, cube->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, regions.size(), regions.getArray());
		recordImageBarrier(cb, cube->image, VK_IMAGE_ASPECT_COLOR_BIT, mipCount, 6,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
		endSingleTimeCommands(cb);
		destroyBufferObj(staging);
		return cube;
	}

	void destroyOffscreenTarget(vkOffscreenTarget_s &rt) {
		if (device == 0) return;
		if (rt.fb != VK_NULL_HANDLE) {
			vkd.DestroyFramebuffer(device, rt.fb, 0);
			rt.fb = VK_NULL_HANDLE;
		}
		destroyTextureObj(rt.depth);
		destroyTextureObj(rt.color);
		rt.w = rt.h = 0;
		rt.curColorLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	}

	bool ensureOffscreenTarget(vkOffscreenTarget_s &rt, u32 newW, u32 newH, VkFormat fmt, bool needDepth, VkRenderPass compatRp) {
		if (rt.fb != VK_NULL_HANDLE && rt.w == newW && rt.h == newH && rt.colorFmt == fmt && rt.hasDepth == needDepth) {
			return false;
		}
		vkd.DeviceWaitIdle(device);
		destroyOffscreenTarget(rt);
		if (newW == 0 || newH == 0) return true;

		if (createImageObj(newW, newH, 1, 1, fmt, 0,
			VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D, rt.color)) {
			return true;
		}
		if (needDepth) {
			if (createImageObj(newW, newH, 1, 1, depthFormat, 0,
				VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
				VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, VK_IMAGE_VIEW_TYPE_2D, rt.depth)) {
				destroyOffscreenTarget(rt);
				return true;
			}
		}

		VkImageView views[2] = { rt.color.view, rt.depth.view };
		VkFramebufferCreateInfo fci;
		memset(&fci, 0, sizeof(fci));
		fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		fci.renderPass = compatRp;
		fci.attachmentCount = needDepth ? 2 : 1;
		fci.pAttachments = views;
		fci.width = newW;
		fci.height = newH;
		fci.layers = 1;
		if (vkd.CreateFramebuffer(device, &fci, 0, &rt.fb) != VK_SUCCESS) {
			destroyOffscreenTarget(rt);
			return true;
		}

		// Initialize color image to SHADER_READ_ONLY_OPTIMAL so it is always safe to sample even before first pass
		VkCommandBuffer cb = beginSingleTimeCommands();
		recordImageBarrier(cb, rt.color.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			0, VK_ACCESS_SHADER_READ_BIT,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
		endSingleTimeCommands(cb);

		rt.curColorLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		rt.w = newW;
		rt.h = newH;
		rt.colorFmt = fmt;
		rt.hasDepth = needDepth;
		return false;
	}

	bool uploadDynamicGeom(const void *src, u32 numBytes, VkBuffer &outBuf, VkDeviceSize &outOffset) {
		if (src == 0 || numBytes == 0) return true;
		const u32 alignedOff = (curGeomOffset + 15u) & ~15u;
		if (curGeomChunk < dynGeomChunks.size() && alignedOff + numBytes <= dynGeomChunks[curGeomChunk].size) {
			vkBufferObj_s &c = dynGeomChunks[curGeomChunk];
			memcpy(c.mapped + alignedOff, src, numBytes);
			outBuf = c.buf;
			outOffset = alignedOff;
			curGeomOffset = alignedOff + numBytes;
			return false;
		}
		if (curGeomChunk + 1 < dynGeomChunks.size() && numBytes <= dynGeomChunks[curGeomChunk + 1].size) {
			curGeomChunk++;
			vkBufferObj_s &c = dynGeomChunks[curGeomChunk];
			memcpy(c.mapped, src, numBytes);
			outBuf = c.buf;
			outOffset = 0;
			curGeomOffset = numBytes;
			return false;
		}
		const u32 allocBytes = (numBytes > VK_DYN_GEOM_CHUNK_BYTES) ? ((numBytes + 65535u) & ~65535u) : VK_DYN_GEOM_CHUNK_BYTES;
		vkBufferObj_s newChunk;
		if (createBufferObj(allocBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, newChunk, true)) {
			return true;
		}
		dynGeomChunks.push_back(newChunk);
		curGeomChunk = dynGeomChunks.size() - 1;
		memcpy(dynGeomChunks[curGeomChunk].mapped, src, numBytes);
		outBuf = dynGeomChunks[curGeomChunk].buf;
		outOffset = 0;
		curGeomOffset = numBytes;
		return false;
	}

	bool ensureDescriptorPoolAvailable() {
		if (curDescPoolIdx < descPools.size() && curDescPoolUsed < VK_DESC_POOL_CHUNK_SETS) {
			return false;
		}
		if (curDescPoolIdx + 1 < descPools.size()) {
			curDescPoolIdx++;
			curDescPoolUsed = 0;
			return false;
		}
		VkDescriptorPoolSize sizes[2];
		sizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
		sizes[0].descriptorCount = VK_DESC_POOL_CHUNK_SETS;
		sizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		sizes[1].descriptorCount = VK_DESC_POOL_CHUNK_SETS * RB_NUM_TEXSLOTS;

		VkDescriptorPoolCreateInfo dpci;
		memset(&dpci, 0, sizeof(dpci));
		dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
		dpci.maxSets = VK_DESC_POOL_CHUNK_SETS;
		dpci.poolSizeCount = 2;
		dpci.pPoolSizes = sizes;
		VkDescriptorPool pool = VK_NULL_HANDLE;
		if (vkd.CreateDescriptorPool(device, &dpci, 0, &pool) != VK_SUCCESS) {
			return true;
		}
		descPools.push_back(pool);
		curDescPoolIdx = descPools.size() - 1;
		curDescPoolUsed = 0;
		return false;
	}

	VkDescriptorSet bindOrReuseDescriptorSet(const VkImageView views[RB_NUM_TEXSLOTS], const VkSampler samplers[RB_NUM_TEXSLOTS]) {
		if (lastDescSet != VK_NULL_HANDLE &&
			memcmp(lastBoundViews, views, sizeof(lastBoundViews)) == 0 &&
			memcmp(lastBoundSamplers, samplers, sizeof(lastBoundSamplers)) == 0) {
			return lastDescSet;
		}
		if (ensureDescriptorPoolAvailable()) {
			return VK_NULL_HANDLE;
		}
		VkDescriptorSetAllocateInfo ai;
		memset(&ai, 0, sizeof(ai));
		ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		ai.descriptorPool = descPools[curDescPoolIdx];
		ai.descriptorSetCount = 1;
		ai.pSetLayouts = &descSetLayout;
		VkDescriptorSet ds = VK_NULL_HANDLE;
		if (vkd.AllocateDescriptorSets(device, &ai, &ds) != VK_SUCCESS) {
			return VK_NULL_HANDLE;
		}
		curDescPoolUsed++;

		VkDescriptorBufferInfo binfo;
		binfo.buffer = uniformArena.buf;
		binfo.offset = 0;
		binfo.range = sizeof(rbUniformBuffer_s);

		VkDescriptorImageInfo iinfos[RB_NUM_TEXSLOTS];
		VkWriteDescriptorSet writes[1 + RB_NUM_TEXSLOTS];
		memset(writes, 0, sizeof(writes));

		writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[0].dstSet = ds;
		writes[0].dstBinding = 0;
		writes[0].descriptorCount = 1;
		writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
		writes[0].pBufferInfo = &binfo;

		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			iinfos[i].sampler = samplers[i];
			iinfos[i].imageView = views[i];
			iinfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

			writes[1 + i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[1 + i].dstSet = ds;
			writes[1 + i].dstBinding = 1 + i;
			writes[1 + i].descriptorCount = 1;
			writes[1 + i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[1 + i].pImageInfo = &iinfos[i];
		}
		vkd.UpdateDescriptorSets(device, 1 + RB_NUM_TEXSLOTS, writes, 0, 0);

		lastDescSet = ds;
		memcpy(lastBoundViews, views, sizeof(lastBoundViews));
		memcpy(lastBoundSamplers, samplers, sizeof(lastBoundSamplers));
		return ds;
	}

	bool ensureShaderModulesLoaded(rbShaderType_e stType) {
		if (vsModules[stType] != VK_NULL_HANDLE && fsModules[stType] != VK_NULL_HANDLE) {
			return false;
		}
		const char *base = VK_GetSpirvBaseName(stType);
		const char *exts[2] = { ".vert.spv", ".frag.spv" };
		VkShaderModule *targets[2] = { &vsModules[stType], &fsModules[stType] };

		for (u32 stage = 0; stage < 2; stage++) {
			str path = "spirv/";
			path.append(base);
			path.append(exts[stage]);
			byte *raw = 0;
			int len = g_vfs->FS_ReadFile(path.c_str(), (void **)&raw);
			if (raw == 0 || len <= 0 || (len % 4) != 0) {
				if (raw) g_vfs->FS_FreeFile(raw);
				if (g_core) g_core->RedWarning("rbVulkan_c: cannot load SPIR-V %s\n", path.c_str());
				return true;
			}
			arraySTD_c<u32> words;
			words.resize((u32)len / 4);
			memcpy(words.getArray(), raw, (size_t)len);
			g_vfs->FS_FreeFile(raw);

			VkShaderModuleCreateInfo smci;
			memset(&smci, 0, sizeof(smci));
			smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			smci.codeSize = (size_t)len;
			smci.pCode = words.getArray();
			if (vkd.CreateShaderModule(device, &smci, 0, targets[stage]) != VK_SUCCESS) {
				if (g_core) g_core->RedWarning("rbVulkan_c: vkCreateShaderModule failed for %s\n", path.c_str());
				return true;
			}
		}
		return false;
	}

	VkPipeline getOrCreatePipeline(const vkPipelineKey_s &key) {
		for (u32 i = 0; i < pipelineCache.size(); i++) {
			if (pipelineCache[i].key.equals(key)) {
				return pipelineCache[i].pipeline;
			}
		}
		if (ensureShaderModulesLoaded((rbShaderType_e)key.shaderType)) {
			return VK_NULL_HANDLE;
		}

		VkPipelineShaderStageCreateInfo stages[2];
		memset(stages, 0, sizeof(stages));
		stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
		stages[0].module = vsModules[key.shaderType];
		stages[0].pName = "main";
		stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
		stages[1].module = fsModules[key.shaderType];
		stages[1].pName = "main";

		VkVertexInputBindingDescription bindDesc;
		bindDesc.binding = 0;
		bindDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
		VkVertexInputAttributeDescription attrs[7];
		u32 attrCount = 0;

		if (key.vertLayout == VK_VLAYOUT_2D) {
			bindDesc.stride = sizeof(r2dVert_s);
			attrs[0].location = 0; attrs[0].binding = 0; attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[0].offset = 0;
			attrs[1].location = 1; attrs[1].binding = 0; attrs[1].format = VK_FORMAT_R32G32_SFLOAT;    attrs[1].offset = 12;
			attrCount = 2;
		} else if (key.vertLayout == VK_VLAYOUT_SHADOW) {
			bindDesc.stride = sizeof(hashVec3_c);
			attrs[0].location = 0; attrs[0].binding = 0; attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[0].offset = 0;
			attrs[1].location = 1; attrs[1].binding = 0; attrs[1].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[1].offset = 0;
			attrs[2].location = 2; attrs[2].binding = 0; attrs[2].format = VK_FORMAT_R8G8B8A8_UNORM;   attrs[2].offset = 0;
			attrs[3].location = 3; attrs[3].binding = 0; attrs[3].format = VK_FORMAT_R32G32_SFLOAT;    attrs[3].offset = 0;
			attrs[4].location = 4; attrs[4].binding = 0; attrs[4].format = VK_FORMAT_R32G32_SFLOAT;    attrs[4].offset = 0;
			attrs[5].location = 5; attrs[5].binding = 0; attrs[5].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[5].offset = 0;
			attrs[6].location = 6; attrs[6].binding = 0; attrs[6].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[6].offset = 0;
			attrCount = 7;
		} else {
			bindDesc.stride = sizeof(rVert_c);
			attrs[0].location = 0; attrs[0].binding = 0; attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[0].offset = 0;
			attrs[1].location = 1; attrs[1].binding = 0; attrs[1].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[1].offset = 12;
			attrs[2].location = 2; attrs[2].binding = 0; attrs[2].format = VK_FORMAT_R8G8B8A8_UNORM;   attrs[2].offset = 24;
			attrs[3].location = 3; attrs[3].binding = 0; attrs[3].format = VK_FORMAT_R32G32_SFLOAT;    attrs[3].offset = 28;
			attrs[4].location = 4; attrs[4].binding = 0; attrs[4].format = VK_FORMAT_R32G32_SFLOAT;    attrs[4].offset = 36;
			attrs[5].location = 5; attrs[5].binding = 0; attrs[5].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[5].offset = 44;
			attrs[6].location = 6; attrs[6].binding = 0; attrs[6].format = VK_FORMAT_R32G32B32_SFLOAT; attrs[6].offset = 56;
			attrCount = 7;
		}

		VkPipelineVertexInputStateCreateInfo vi;
		memset(&vi, 0, sizeof(vi));
		vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
		vi.vertexBindingDescriptionCount = 1;
		vi.pVertexBindingDescriptions = &bindDesc;
		vi.vertexAttributeDescriptionCount = attrCount;
		vi.pVertexAttributeDescriptions = attrs;

		VkPipelineInputAssemblyStateCreateInfo ia;
		memset(&ia, 0, sizeof(ia));
		ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
		ia.topology = (VkPrimitiveTopology)key.topology;

		VkPipelineViewportStateCreateInfo vp;
		memset(&vp, 0, sizeof(vp));
		vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
		vp.viewportCount = 1;
		vp.scissorCount = 1;

		VkPipelineRasterizationStateCreateInfo rs;
		memset(&rs, 0, sizeof(rs));
		rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
		rs.polygonMode = fillModeNonSolidSupported ? (VkPolygonMode)key.polygonMode : VK_POLYGON_MODE_FILL;
		rs.cullMode = key.cullMode;
		// Vulkan framebuffer (x_fb, y_fb) after RB_CLIP_VULKAN (-y_ndc) matches D3D10/D3D11 FrontCounterClockwise = TRUE
		rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
		rs.depthBiasEnable = VK_TRUE;
		rs.lineWidth = 1.0f;

		VkPipelineMultisampleStateCreateInfo ms;
		memset(&ms, 0, sizeof(ms));
		ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
		ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

		VkPipelineDepthStencilStateCreateInfo ds;
		memset(&ds, 0, sizeof(ds));
		ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
		ds.depthTestEnable = key.depthTest ? VK_TRUE : VK_FALSE;
		ds.depthWriteEnable = key.depthWrite ? VK_TRUE : VK_FALSE;
		ds.depthCompareOp = (VkCompareOp)key.depthCompare;
		ds.stencilTestEnable = key.stencilTest ? VK_TRUE : VK_FALSE;
		ds.front.failOp = VK_STENCIL_OP_KEEP;
		ds.front.passOp = VK_STENCIL_OP_KEEP;
		ds.front.depthFailOp = (VkStencilOp)key.stencilDepthFailOp;
		ds.front.compareOp = (VkCompareOp)key.stencilCompare;
		ds.front.compareMask = 0xFF;
		ds.front.writeMask = 0xFF;
		ds.front.reference = 0;
		ds.back = ds.front;

		VkPipelineColorBlendAttachmentState cba;
		memset(&cba, 0, sizeof(cba));
		cba.blendEnable = key.blendEnable ? VK_TRUE : VK_FALSE;
		cba.srcColorBlendFactor = (VkBlendFactor)key.srcBlend;
		cba.dstColorBlendFactor = (VkBlendFactor)key.dstBlend;
		cba.colorBlendOp = VK_BLEND_OP_ADD;
		cba.srcAlphaBlendFactor = key.blendEnable ? VK_MapBlendAlpha(
			(key.srcBlend == VK_BLEND_FACTOR_SRC_COLOR) ? BM_SRC_COLOR :
			(key.srcBlend == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR) ? BM_ONE_MINUS_SRC_COLOR :
			(key.srcBlend == VK_BLEND_FACTOR_DST_COLOR) ? BM_DST_COLOR :
			(key.srcBlend == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR) ? BM_ONE_MINUS_DST_COLOR : BM_ONE) : VK_BLEND_FACTOR_ONE;
		// Exact alpha blend mapping for destination factor too:
		if (key.blendEnable) {
			cba.srcAlphaBlendFactor = (VkBlendFactor)key.srcBlend;
			if (cba.srcAlphaBlendFactor == VK_BLEND_FACTOR_SRC_COLOR) cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
			else if (cba.srcAlphaBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR) cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			else if (cba.srcAlphaBlendFactor == VK_BLEND_FACTOR_DST_COLOR) cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_DST_ALPHA;
			else if (cba.srcAlphaBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR) cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;

			cba.dstAlphaBlendFactor = (VkBlendFactor)key.dstBlend;
			if (cba.dstAlphaBlendFactor == VK_BLEND_FACTOR_SRC_COLOR) cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
			else if (cba.dstAlphaBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR) cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			else if (cba.dstAlphaBlendFactor == VK_BLEND_FACTOR_DST_COLOR) cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_DST_ALPHA;
			else if (cba.dstAlphaBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR) cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
		} else {
			cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
			cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
		}
		cba.alphaBlendOp = VK_BLEND_OP_ADD;
		cba.colorWriteMask = key.colorWriteMask;

		VkPipelineColorBlendStateCreateInfo cb;
		memset(&cb, 0, sizeof(cb));
		cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
		cb.attachmentCount = 1;
		cb.pAttachments = &cba;

		VkDynamicState dynStates[3] = {
			VK_DYNAMIC_STATE_VIEWPORT,
			VK_DYNAMIC_STATE_SCISSOR,
			VK_DYNAMIC_STATE_DEPTH_BIAS
		};
		VkPipelineDynamicStateCreateInfo dyn;
		memset(&dyn, 0, sizeof(dyn));
		dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
		dyn.dynamicStateCount = 3;
		dyn.pDynamicStates = dynStates;

		VkRenderPass compatRp = mainRpClear;
		if (key.rpFamily == VK_RPFAMILY_POST) compatRp = postRpClear;
		else if (key.rpFamily == VK_RPFAMILY_SHADOW) compatRp = shadowRpClear;

		VkGraphicsPipelineCreateInfo gpci;
		memset(&gpci, 0, sizeof(gpci));
		gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		gpci.stageCount = 2;
		gpci.pStages = stages;
		gpci.pVertexInputState = &vi;
		gpci.pInputAssemblyState = &ia;
		gpci.pViewportState = &vp;
		gpci.pRasterizationState = &rs;
		gpci.pMultisampleState = &ms;
		gpci.pDepthStencilState = (key.rpFamily == VK_RPFAMILY_POST) ? 0 : &ds;
		gpci.pColorBlendState = &cb;
		gpci.pDynamicState = &dyn;
		gpci.layout = pipelineLayout;
		gpci.renderPass = compatRp;
		gpci.subpass = 0;

		VkPipeline pipe = VK_NULL_HANDLE;
		VkResult res = vkd.CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, 0, &pipe);
		if (res != VK_SUCCESS || pipe == VK_NULL_HANDLE) {
			if (g_core) g_core->RedWarning("rbVulkan_c: vkCreateGraphicsPipelines failed (%d)\n", (int)res);
			return VK_NULL_HANDLE;
		}
		vkPipelineEntry_s e;
		e.key = key;
		e.pipeline = pipe;
		pipelineCache.push_back(e);
		return pipe;
	}

	bool shouldUseScreenRT() const {
		return rb_forceBlur.getInt() != 0 || rb_forceBloom.getInt() != 0;
	}

	void endActiveRenderPass() {
		if (inFrameRecording && inRenderPass) {
			vkd.CmdEndRenderPass(frameCmdBuf);
			inRenderPass = false;
		}
	}

	void beginTargetRenderPass(VkRenderPass rp, VkFramebuffer fb, vkRenderPassFamily_e fam, u32 w, u32 h, bool doClear, float clearR, float clearG, float clearB, float clearA) {
		endActiveRenderPass();
		VkClearValue clears[2];
		memset(clears, 0, sizeof(clears));
		clears[0].color.float32[0] = clearR;
		clears[0].color.float32[1] = clearG;
		clears[0].color.float32[2] = clearB;
		clears[0].color.float32[3] = clearA;
		clears[1].depthStencil.depth = 1.0f;
		clears[1].depthStencil.stencil = 0;

		VkRenderPassBeginInfo rpbi;
		memset(&rpbi, 0, sizeof(rpbi));
		rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		rpbi.renderPass = rp;
		rpbi.framebuffer = fb;
		rpbi.renderArea.offset.x = 0;
		rpbi.renderArea.offset.y = 0;
		rpbi.renderArea.extent.width = w;
		rpbi.renderArea.extent.height = h;
		rpbi.clearValueCount = doClear ? ((fam == VK_RPFAMILY_POST) ? 1 : 2) : 0;
		rpbi.pClearValues = doClear ? clears : 0;

		vkd.CmdBeginRenderPass(frameCmdBuf, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
		inRenderPass = true;
		activeRpFamily = fam;
		activeRpW = w;
		activeRpH = h;
	}

	void bindActiveMainTarget(bool clearTarget) {
		if (!inFrameRecording) return;
		if (shouldUseScreenRT() && !ensureOffscreenTarget(screenRT, winWidth, winHeight, swapFormat, true, mainRpClear)) {
			beginTargetRenderPass(clearTarget ? mainRpClear : mainRpLoad, screenRT.fb, VK_RPFAMILY_MAIN, winWidth, winHeight, clearTarget, 0.f, 0.f, 0.f, 0.f);
			screenRT.curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		} else {
			beginTargetRenderPass(clearTarget ? mainRpClear : mainRpLoad, swapFramebuffers[curImageIndex], VK_RPFAMILY_MAIN, winWidth, winHeight, clearTarget, 0.f, 0.f, 0.f, 0.f);
		}
	}

	void applyViewportAndScissor(u32 w, u32 h, float minZ, float maxZ) {
		if (!inFrameRecording) return;
		VkViewport vp;
		vp.x = 0.f;
		vp.y = 0.f;
		vp.width = (float)(w ? w : 1);
		vp.height = (float)(h ? h : 1);
		vp.minDepth = minZ;
		vp.maxDepth = maxZ;
		vkd.CmdSetViewport(frameCmdBuf, 0, 1, &vp);

		VkRect2D sc;
		sc.offset.x = 0;
		sc.offset.y = 0;
		sc.extent.width = w ? w : 1;
		sc.extent.height = h ? h : 1;
		vkd.CmdSetScissor(frameCmdBuf, 0, 1, &sc);
	}

	u32 allocUniformOffset(const rbUniformBuffer_s &inU, const rbShaderPermutation_s &perm) {
		if (uniformDrawCursor >= VK_MAX_DRAWS_PER_FRAME) {
			uniformDrawCursor = VK_MAX_DRAWS_PER_FRAME - 1;
		}
		const u32 byteOffset = uniformDrawCursor * VK_UNIFORM_SLOT_STRIDE;
		uniformDrawCursor++;
		rbUniformBuffer_s *dst = (rbUniformBuffer_s *)(uniformArena.mapped + byteOffset);
		memcpy(dst, &inU, sizeof(rbUniformBuffer_s));
		dst->permFlags[0] = perm.flags;
		dst->permFlags[1] = (u32)perm.reliefMappingMode;
		dst->permFlags[2] = (u32)perm.cubeMapMode;
		dst->permFlags[3] = (u32)perm.postProcessMode;
		return byteOffset;
	}

	VkImageView resolveTex2DView(textureAPI_i *tex) const {
		vkTextureObj_s *t = tex ? (vkTextureObj_s *)tex->getInternalHandleV() : 0;
		return (t && t->view != VK_NULL_HANDLE) ? t->view : whiteTex2D->view;
	}

	bool bindStageAndPipeline(const rbEvaluatedStage_s &desc, VkPrimitiveTopology topo, vkVertLayoutKind_e vlayout) {
		if (!inFrameRecording || !inRenderPass) return true;
		if (desc.disableStencilTest && stencilTestEnabled) {
			stencilTestEnabled = false;
		}

		vkPipelineKey_s key;
		memset(&key, 0, sizeof(key));
		key.rpFamily = (u8)activeRpFamily;
		key.shaderType = (u8)desc.perm.shaderType;
		key.vertLayout = (u8)vlayout;
		key.topology = (u8)topo;
		key.polygonMode = (u8)curPolygonMode;
		if (desc.cullType == CT_TWO_SIDED) key.cullMode = VK_CULL_MODE_NONE;
		else if (desc.cullType == CT_BACK_SIDED) key.cullMode = VK_CULL_MODE_BACK_BIT;
		else key.cullMode = VK_CULL_MODE_FRONT_BIT;

		const bool is3D = !st.is2D && (activeRpFamily != VK_RPFAMILY_POST);
		key.depthTest = is3D ? 1 : 0;
		key.depthWrite = (is3D && desc.depthWrite) ? 1 : 0;
		key.depthCompare = (u8)VK_COMPARE_OP_LESS_OR_EQUAL;
		key.stencilTest = (is3D && stencilTestEnabled) ? 1 : 0;
		key.stencilCompare = (u8)VK_COMPARE_OP_EQUAL;
		key.stencilDepthFailOp = (u8)VK_STENCIL_OP_KEEP;

		key.blendEnable = desc.blend.isNonZero() ? 1 : 0;
		key.srcBlend = (u8)(key.blendEnable ? VK_MapBlendColor(desc.blend.src) : VK_BLEND_FACTOR_ONE);
		key.dstBlend = (u8)(key.blendEnable ? VK_MapBlendColor(desc.blend.dst) : VK_BLEND_FACTOR_ZERO);
		u8 wmask = 0;
		if (desc.colorMask[0]) wmask |= VK_COLOR_COMPONENT_R_BIT;
		if (desc.colorMask[1]) wmask |= VK_COLOR_COMPONENT_G_BIT;
		if (desc.colorMask[2]) wmask |= VK_COLOR_COMPONENT_B_BIT;
		if (desc.colorMask[3]) wmask |= VK_COLOR_COMPONENT_A_BIT;
		key.colorWriteMask = wmask;

		VkPipeline pipe = getOrCreatePipeline(key);
		if (pipe == VK_NULL_HANDLE) {
			return true;
		}

		VkImageView views[RB_NUM_TEXSLOTS];
		VkSampler samplers[RB_NUM_TEXSLOTS];
		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			if (i == RB_TEXSLOT_CUBEMAP) {
				vkTextureObj_s *cm = desc.cubeMap ? (vkTextureObj_s *)desc.cubeMap->getInternalHandleV() : 0;
				views[i] = (cm && cm->view != VK_NULL_HANDLE) ? cm->view : whiteTexCube->view;
				samplers[i] = sampLinearClamp;
			} else if (i >= RB_TEXSLOT_SHADOW0) {
				views[i] = whiteTex2D->view;
				samplers[i] = sampPointClamp;
			} else {
				textureAPI_i *t = desc.textures[i];
				views[i] = resolveTex2DView(t);
				bool cl = t && (t->getWrapMode() == TWM_CLAMP || t->getWrapMode() == TWM_CLAMP_TO_EDGE);
				samplers[i] = cl ? sampLinearClamp : sampLinearWrap;
			}
		}

		if (activeRpFamily != VK_RPFAMILY_SHADOW && st.r_shadows == 2) {
			if (st.curLight) {
				if (st.curLight->isSpotLight()) {
					if (spotShadowRT.color.view != VK_NULL_HANDLE && spotShadowRT.curColorLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
						views[RB_TEXSLOT_SHADOW0] = spotShadowRT.color.view;
					}
				} else {
					for (u32 s = 0; s < 6; s++) {
						if (pointShadowRT[s].color.view != VK_NULL_HANDLE && pointShadowRT[s].curColorLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
							views[RB_TEXSLOT_SHADOW0 + s] = pointShadowRT[s].color.view;
						}
					}
				}
			} else if (st.bHasSunLight) {
				for (u32 l = 0; l < 3; l++) {
					if (sunShadowRT[l].color.view != VK_NULL_HANDLE && sunShadowRT[l].curColorLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
						views[RB_TEXSLOT_SHADOW0 + l] = sunShadowRT[l].color.view;
					}
				}
			}
		}

		VkDescriptorSet ds = bindOrReuseDescriptorSet(views, samplers);
		if (ds == VK_NULL_HANDLE) {
			return true;
		}
		u32 dynOffset = allocUniformOffset(desc.uniforms, desc.perm);

		vkd.CmdBindPipeline(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
		applyViewportAndScissor(st.viewPortWidth, st.viewPortHeight, desc.minDepth, desc.maxDepth);
		vkd.CmdSetDepthBias(frameCmdBuf, desc.polygonOffsetUnits, 0.f, desc.polygonOffsetFactor);
		vkd.CmdBindDescriptorSets(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &ds, 1, &dynOffset);
		return false;
	}

	void drawIndexed3DBuffers(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (!inFrameRecording || !inRenderPass || rb_ignoreDrawCalls3D.getInt() || verts.size() == 0 || indices.getNumIndices() == 0) {
			return;
		}
		vkBufferObj_s *gpuVB = (vkBufferObj_s *)verts.getInternalHandleVoid();
		vkBufferObj_s *gpuIB = (vkBufferObj_s *)indices.getInternalHandleVoid();
		VkBuffer vb = VK_NULL_HANDLE;
		VkBuffer ib = VK_NULL_HANDLE;
		VkDeviceSize vbOff = 0;
		VkDeviceSize ibOff = 0;
		const bool usedGPU = (gpuVB != 0 && gpuIB != 0);

		if (gpuVB) {
			vb = gpuVB->buf;
		} else if (uploadDynamicGeom(verts.getArray(), verts.getSizeInBytes(), vb, vbOff)) {
			return;
		}
		if (gpuIB) {
			ib = gpuIB->buf;
		} else if (uploadDynamicGeom(indices.getArray(), indices.getSizeInBytes(), ib, ibOff)) {
			return;
		}

		vkd.CmdBindVertexBuffers(frameCmdBuf, 0, 1, &vb, &vbOff);
		vkd.CmdBindIndexBuffer(frameCmdBuf, ib, ibOff, indices.is32Bit() ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
		vkd.CmdDrawIndexed(frameCmdBuf, indices.getNumIndices(), 1, 0, 0, 0);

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
		if (!inFrameRecording || !inRenderPass || lineVerts == 0 || numVerts < 2) return;
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (rgba) {
			desc.uniforms.materialColor[0] = rgba[0];
			desc.uniforms.materialColor[1] = rgba[1];
			desc.uniforms.materialColor[2] = rgba[2];
			desc.uniforms.materialColor[3] = 1.f;
		}
		if (bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_VLAYOUT_3D)) return;
		VkBuffer vb = VK_NULL_HANDLE;
		VkDeviceSize vbOff = 0;
		if (uploadDynamicGeom(lineVerts, numVerts * sizeof(rVert_c), vb, vbOff)) return;
		vkd.CmdBindVertexBuffers(frameCmdBuf, 0, 1, &vb, &vbOff);
		vkd.CmdDraw(frameCmdBuf, numVerts, 1, 0, 0);
	}

	void stopDrawingShadowVolumes() {
		if (!bDrawingShadowVolumes) return;
		curPolygonMode = VK_POLYGON_MODE_FILL;
		bDrawingShadowVolumes = false;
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
	}
	virtual void setViewPort(u32 newWidth, u32 newHeight) {
		st.setViewPortSize(newWidth, newHeight);
		applyViewportAndScissor(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
	}

	virtual void setCurLight(const rLightAPI_i *light) {
		if (st.curLight == light) return;
		st.curLight = light;
		if (inFrameRecording && inRenderPass && activeRpFamily == VK_RPFAMILY_MAIN) {
			VkClearAttachment ca;
			memset(&ca, 0, sizeof(ca));
			ca.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
			ca.clearValue.depthStencil.stencil = 0;
			VkClearRect cr;
			memset(&cr, 0, sizeof(cr));
			cr.rect.extent.width = activeRpW;
			cr.rect.extent.height = activeRpH;
			cr.layerCount = 1;
			vkd.CmdClearAttachments(frameCmdBuf, 1, &ca, 1, &cr);
		}
	}

	void transitionOffscreenToShaderRead(vkOffscreenTarget_s &rt) {
		if (!inFrameRecording || rt.color.image == VK_NULL_HANDLE) return;
		if (rt.curColorLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) return;
		recordImageBarrier(frameCmdBuf, rt.color.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
			rt.curColorLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
		rt.curColorLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}

	virtual void setBDrawingSunShadowMapPass(bool bNewDrawingSunShadowMapPass, int newSunShadowMapLOD) {
		if (!inFrameRecording) return;
		if (st.bDrawingSunShadowMapPass == bNewDrawingSunShadowMapPass && st.shadowMapLOD == newSunShadowMapLOD) {
			return;
		}
		if (bNewDrawingSunShadowMapPass) {
			u32 smSize = 1024;
			if (rb_forceSunShadowMapSize.getInt() > 0) {
				smSize = (u32)rb_forceSunShadowMapSize.getInt();
			}
			int lod = (newSunShadowMapLOD < 0) ? 0 : ((newSunShadowMapLOD > 2) ? 2 : newSunShadowMapLOD);
			endActiveRenderPass();
			if (!ensureOffscreenTarget(sunShadowRT[lod], smSize, smSize, VK_FORMAT_R32_SFLOAT, true, shadowRpClear)) {
				beginTargetRenderPass(shadowRpClear, sunShadowRT[lod].fb, VK_RPFAMILY_SHADOW, smSize, smSize, true, 1.f, 1.f, 1.f, 1.f);
				sunShadowRT[lod].curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			}
			st.beginSunShadowPass(lod, smSize);
		} else {
			int prevLod = (st.shadowMapLOD < 0) ? 0 : ((st.shadowMapLOD > 2) ? 2 : st.shadowMapLOD);
			endActiveRenderPass();
			transitionOffscreenToShaderRead(sunShadowRT[prevLod]);
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			bindActiveMainTarget(false);
			applyViewportAndScissor(winWidth, winHeight, 0.f, 1.f);
		}
	}

	virtual void setCurrentDrawCallCubeMapSide(int iCubeSide) {
		if (!inFrameRecording || iCubeSide == st.curCubeMapSide) return;
		if (iCubeSide == -1) {
			vkOffscreenTarget_s *prev = (st.curLight && st.curLight->isSpotLight()) ? &spotShadowRT : &pointShadowRT[st.curCubeMapSide];
			endActiveRenderPass();
			transitionOffscreenToShaderRead(*prev);
			st.restoreCameraAfterShadowPass(winWidth, winHeight);
			bindActiveMainTarget(false);
			applyViewportAndScissor(winWidth, winHeight, 0.f, 1.f);
			return;
		}
		if (st.curCubeMapSide >= 0) {
			vkOffscreenTarget_s *prev = (st.curLight && st.curLight->isSpotLight()) ? &spotShadowRT : &pointShadowRT[st.curCubeMapSide];
			endActiveRenderPass();
			transitionOffscreenToShaderRead(*prev);
		} else {
			endActiveRenderPass();
		}
		vkOffscreenTarget_s *target = (st.curLight && st.curLight->isSpotLight()) ? &spotShadowRT : &pointShadowRT[iCubeSide];
		if (!ensureOffscreenTarget(*target, st.curShadowMapW, st.curShadowMapH, VK_FORMAT_R32_SFLOAT, true, shadowRpClear)) {
			beginTargetRenderPass(shadowRpClear, target->fb, VK_RPFAMILY_SHADOW, st.curShadowMapW, st.curShadowMapH, true, 1.f, 1.f, 1.f, 1.f);
			target->curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		}
		st.beginPointOrSpotShadowPass(iCubeSide);
	}

	virtual void beginFrame() {
		if (device == 0 || swapchain == VK_NULL_HANDLE) return;

		vkd.WaitForFences(device, 1, &frameFence, VK_TRUE, ~0ULL);
		VkResult acq = vkd.AcquireNextImageKHR(device, swapchain, ~0ULL, imageAvailableSem, VK_NULL_HANDLE, &curImageIndex);
		if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) {
			return;
		}
		vkd.ResetFences(device, 1, &frameFence);

		uniformDrawCursor = 0;
		curGeomChunk = 0;
		curGeomOffset = 0;
		for (u32 i = 0; i < descPools.size(); i++) {
			vkd.ResetDescriptorPool(device, descPools[i], 0);
		}
		curDescPoolIdx = 0;
		curDescPoolUsed = 0;
		lastDescSet = VK_NULL_HANDLE;
		memset(lastBoundViews, 0, sizeof(lastBoundViews));
		memset(lastBoundSamplers, 0, sizeof(lastBoundSamplers));

		vkd.ResetCommandBuffer(frameCmdBuf, 0);
		VkCommandBufferBeginInfo bi;
		memset(&bi, 0, sizeof(bi));
		bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkd.BeginCommandBuffer(frameCmdBuf, &bi);

		inFrameRecording = true;
		imageWaitPending = true;
		bindActiveMainTarget(true);
		applyViewportAndScissor(winWidth, winHeight, 0.f, 1.f);
		st.beginFrame(g_ms);
	}

	virtual void endFrame() {
		if (!inFrameRecording) return;
		stopDrawingShadowVolumes();
		endActiveRenderPass();

		recordImageBarrier(frameCmdBuf, swapImages[curImageIndex], VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
			VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
			VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);

		vkd.EndCommandBuffer(frameCmdBuf);
		inFrameRecording = false;

		VkFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		VkSubmitInfo si;
		memset(&si, 0, sizeof(si));
		si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		if (imageWaitPending) {
			si.waitSemaphoreCount = 1;
			si.pWaitSemaphores = &imageAvailableSem;
			si.pWaitDstStageMask = &waitStage;
			imageWaitPending = false;
		}
		si.commandBufferCount = 1;
		si.pCommandBuffers = &frameCmdBuf;
		si.signalSemaphoreCount = 1;
		si.pSignalSemaphores = &renderFinishedSem;
		vkd.QueueSubmit(graphicsQueue, 1, &si, frameFence);

		VkPresentInfoKHR pi;
		memset(&pi, 0, sizeof(pi));
		pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		pi.waitSemaphoreCount = 1;
		pi.pWaitSemaphores = &renderFinishedSem;
		pi.swapchainCount = 1;
		pi.pSwapchains = &swapchain;
		pi.pImageIndices = &curImageIndex;
		vkd.QueuePresentKHR(graphicsQueue, &pi);

		vkd.WaitForFences(device, 1, &frameFence, VK_TRUE, ~0ULL);
		lastPresentedImageIndex = curImageIndex;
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
		if (!inFrameRecording || !inRenderPass || activeRpFamily == VK_RPFAMILY_POST) return;
		VkClearAttachment ca;
		memset(&ca, 0, sizeof(ca));
		ca.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
		ca.clearValue.depthStencil.depth = 1.0f;
		VkClearRect cr;
		memset(&cr, 0, sizeof(cr));
		cr.rect.extent.width = activeRpW;
		cr.rect.extent.height = activeRpH;
		cr.layerCount = 1;
		vkd.CmdClearAttachments(frameCmdBuf, 1, &ca, 1, &cr);
	}

	void drawPostProcessQuad(VkImageView src0, VkImageView src1, s32 postMode, u32 targetW, u32 targetH) {
		if (!inFrameRecording || !inRenderPass) return;
		rbShaderPermutation_s perm;
		perm.shaderType = RB_SHADER_2D;
		perm.postProcessMode = postMode;

		vkPipelineKey_s key;
		memset(&key, 0, sizeof(key));
		key.rpFamily = (u8)activeRpFamily;
		key.shaderType = (u8)RB_SHADER_2D;
		key.vertLayout = (u8)VK_VLAYOUT_2D;
		key.topology = (u8)VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		key.polygonMode = (u8)VK_POLYGON_MODE_FILL;
		key.cullMode = VK_CULL_MODE_NONE;
		key.depthCompare = (u8)VK_COMPARE_OP_ALWAYS;
		key.colorWriteMask = 0xF;

		VkPipeline pipe = getOrCreatePipeline(key);
		if (pipe == VK_NULL_HANDLE) return;

		VkImageView views[RB_NUM_TEXSLOTS];
		VkSampler samplers[RB_NUM_TEXSLOTS];
		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			views[i] = (i == RB_TEXSLOT_CUBEMAP) ? whiteTexCube->view : whiteTex2D->view;
			samplers[i] = sampLinearClamp;
		}
		if (src0 != VK_NULL_HANDLE) views[0] = src0;
		if (src1 != VK_NULL_HANDLE) views[1] = src1;

		VkDescriptorSet ds = bindOrReuseDescriptorSet(views, samplers);
		if (ds == VK_NULL_HANDLE) return;

		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		u32 dynOff = allocUniformOffset(u, perm);

		vkd.CmdBindPipeline(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
		applyViewportAndScissor(targetW, targetH, 0.f, 1.f);
		vkd.CmdSetDepthBias(frameCmdBuf, 0.f, 0.f, 0.f);
		vkd.CmdBindDescriptorSets(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &ds, 1, &dynOff);

		r2dVert_s quad[4];
		u16 idx[6];
		RB_BuildFullScreenQuad2D((float)winWidth, (float)winHeight, false, quad, idx);
		VkBuffer vb = VK_NULL_HANDLE, ib = VK_NULL_HANDLE;
		VkDeviceSize vbOff = 0, ibOff = 0;
		if (!uploadDynamicGeom(quad, sizeof(quad), vb, vbOff) && !uploadDynamicGeom(idx, sizeof(idx), ib, ibOff)) {
			vkd.CmdBindVertexBuffers(frameCmdBuf, 0, 1, &vb, &vbOff);
			vkd.CmdBindIndexBuffer(frameCmdBuf, ib, ibOff, VK_INDEX_TYPE_UINT16);
			vkd.CmdDrawIndexed(frameCmdBuf, 6, 1, 0, 0, 0);
		}
	}

	virtual void setup2DView() {
		if (!inFrameRecording) return;
		stopDrawingShadowVolumes();
		stencilTestEnabled = false;
		st.setup2DView(winWidth, winHeight);

		if (shouldUseScreenRT() && screenRT.fb != VK_NULL_HANDLE) {
			endActiveRenderPass();
			transitionOffscreenToShaderRead(screenRT);
			ensureOffscreenTarget(screenRT2, winWidth, winHeight, swapFormat, false, postRpClear);

			if (rb_forceBloom.getInt() == 0) {
				beginTargetRenderPass(postRpClear, screenRT2.fb, VK_RPFAMILY_POST, winWidth, winHeight, true, 0.f, 0.f, 0.f, 1.f);
				screenRT2.curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				drawPostProcessQuad(screenRT.color.view, VK_NULL_HANDLE, RBPOST_BLUR_H, winWidth, winHeight);
				endActiveRenderPass();
				transitionOffscreenToShaderRead(screenRT2);

				beginTargetRenderPass(mainRpClear, swapFramebuffers[curImageIndex], VK_RPFAMILY_MAIN, winWidth, winHeight, true, 0.f, 0.f, 0.f, 1.f);
				drawPostProcessQuad(screenRT2.color.view, VK_NULL_HANDLE, RBPOST_BLUR_V, winWidth, winHeight);
			} else {
				const u32 qw = (winWidth > 4) ? (winWidth / 4) : 1;
				const u32 qh = (winHeight > 4) ? (winHeight / 4) : 1;
				ensureOffscreenTarget(quarterRT, qw, qh, swapFormat, false, postRpClear);

				beginTargetRenderPass(postRpClear, quarterRT.fb, VK_RPFAMILY_POST, qw, qh, true, 0.f, 0.f, 0.f, 1.f);
				quarterRT.curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				drawPostProcessQuad(screenRT.color.view, VK_NULL_HANDLE, RBPOST_NONE, qw, qh);
				endActiveRenderPass();
				transitionOffscreenToShaderRead(quarterRT);

				beginTargetRenderPass(postRpClear, screenRT2.fb, VK_RPFAMILY_POST, winWidth, winHeight, true, 0.f, 0.f, 0.f, 1.f);
				screenRT2.curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				drawPostProcessQuad(screenRT.color.view, quarterRT.color.view, RBPOST_BLOOM, winWidth, winHeight);
				endActiveRenderPass();
				transitionOffscreenToShaderRead(screenRT2);

				beginTargetRenderPass(mainRpClear, screenRT.fb, VK_RPFAMILY_MAIN, winWidth, winHeight, true, 0.f, 0.f, 0.f, 1.f);
				screenRT.curColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
				drawPostProcessQuad(screenRT2.color.view, VK_NULL_HANDLE, RBPOST_BLUR_H, winWidth, winHeight);
				endActiveRenderPass();
				transitionOffscreenToShaderRead(screenRT);

				beginTargetRenderPass(mainRpClear, swapFramebuffers[curImageIndex], VK_RPFAMILY_MAIN, winWidth, winHeight, true, 0.f, 0.f, 0.f, 1.f);
				drawPostProcessQuad(screenRT.color.view, VK_NULL_HANDLE, RBPOST_BLUR_V, winWidth, winHeight);
			}
		}

		applyViewportAndScissor(winWidth, winHeight, 0.f, 1.f);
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
		if (!inFrameRecording || !inRenderPass || verts == 0 || indices == 0 || numVerts == 0 || numIndices < 3) return;
		stopDrawingShadowVolumes();

		VkBuffer vb = VK_NULL_HANDLE, ib = VK_NULL_HANDLE;
		VkDeviceSize vbOff = 0, ibOff = 0;
		if (uploadDynamicGeom(verts, numVerts * sizeof(r2dVert_s), vb, vbOff)) return;
		if (uploadDynamicGeom(indices, numIndices * sizeof(u16), ib, ibOff)) return;

		u32 numStages = (st.lastMat && st.lastMat->getNumStages() > 0) ? st.lastMat->getNumStages() : 1;
		for (u32 i = 0; i < numStages; i++) {
			rbEvaluatedStage_s desc;
			RB_Evaluate2DStage(st, i, desc);
			if (desc.skipStage) continue;
			if (bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_2D)) continue;
			vkd.CmdBindVertexBuffers(frameCmdBuf, 0, 1, &vb, &vbOff);
			vkd.CmdBindIndexBuffer(frameCmdBuf, ib, ibOff, VK_INDEX_TYPE_UINT16);
			vkd.CmdDrawIndexed(frameCmdBuf, numIndices, 1, 0, 0, 0);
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
		curPolygonMode = VK_POLYGON_MODE_LINE;
		if (!bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) {
			drawIndexed3DBuffers(verts, indices);
		}
		curPolygonMode = VK_POLYGON_MODE_FILL;
		applyViewportAndScissor(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
		stencilTestEnabled = savedStencil;
	}

	virtual void drawElements(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices) {
		if (!inFrameRecording || !inRenderPass || verts.size() == 0 || indices.getNumIndices() == 0) return;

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
			if (!bindStageAndPipeline(depthDesc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) {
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
			if (bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) continue;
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
		if (!inFrameRecording || !inRenderPass || verts.size() == 0 || indices.getNumIndices() == 0) return;
		drawWireframeOverlay(verts, indices, false);
	}

	virtual void drawElementsWithSingleTexture(const rVertexBuffer_c &verts, const rIndexBuffer_c &indices, textureAPI_i *tex) {
		if (!inFrameRecording || !inRenderPass || tex == 0 || verts.size() == 0 || indices.getNumIndices() == 0) return;
		stopDrawingShadowVolumes();
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, tex, RB_SHADER_GENERIC, desc);
		if (!bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) {
			drawIndexed3DBuffers(verts, indices);
		}
	}

	virtual void drawIndexedShadowVolume(const rPointBuffer_c *points, const rIndexBuffer_c *indices) {
		if (!inFrameRecording || !inRenderPass || points == 0 || indices == 0 || points->size() == 0 || indices->getNumIndices() == 0) return;

		VkBuffer vb = VK_NULL_HANDLE, ib = VK_NULL_HANDLE;
		VkDeviceSize vbOff = 0, ibOff = 0;
		if (uploadDynamicGeom(points->getArray(), points->getSizeInBytes(), vb, vbOff)) return;
		if (uploadDynamicGeom(indices->getArray(), indices->getSizeInBytes(), ib, ibOff)) return;

		rbShaderPermutation_s perm;
		perm.shaderType = RB_SHADER_DEPTH_PASS;
		rbUniformBuffer_s u;
		u.clear();
		RB_FillCommonUniforms(st, u);
		u.materialColor[0] = 1.f;
		u.materialColor[1] = 1.f;
		u.materialColor[2] = 0.f;
		u.materialColor[3] = 0.5f;

		VkImageView views[RB_NUM_TEXSLOTS];
		VkSampler samplers[RB_NUM_TEXSLOTS];
		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			views[i] = (i == RB_TEXSLOT_CUBEMAP) ? whiteTexCube->view : whiteTex2D->view;
			samplers[i] = sampLinearClamp;
		}
		VkDescriptorSet ds = bindOrReuseDescriptorSet(views, samplers);
		if (ds == VK_NULL_HANDLE) return;
		u32 dynOff = allocUniformOffset(u, perm);

		if (rb_showShadowVolumes.getInt()) {
			vkPipelineKey_s k;
			memset(&k, 0, sizeof(k));
			k.rpFamily = (u8)activeRpFamily;
			k.shaderType = (u8)RB_SHADER_DEPTH_PASS;
			k.vertLayout = (u8)VK_VLAYOUT_SHADOW;
			k.topology = (u8)VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			k.polygonMode = (u8)((rb_showShadowVolumes.getInt() == 2) ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL);
			k.cullMode = (st.resolveCullType(CT_FRONT_SIDED, false) == CT_BACK_SIDED) ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT;
			k.depthTest = 1;
			k.depthCompare = (u8)VK_COMPARE_OP_LESS_OR_EQUAL;
			k.blendEnable = 1;
			k.srcBlend = (u8)VK_BLEND_FACTOR_ONE;
			k.dstBlend = (u8)VK_BLEND_FACTOR_ONE;
			k.colorWriteMask = 0xF;
			VkPipeline p = getOrCreatePipeline(k);
			if (p != VK_NULL_HANDLE) {
				vkd.CmdBindPipeline(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
				applyViewportAndScissor(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
				vkd.CmdSetDepthBias(frameCmdBuf, 0.f, 0.f, 0.f);
				vkd.CmdBindDescriptorSets(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &ds, 1, &dynOff);
				vkd.CmdBindVertexBuffers(frameCmdBuf, 0, 1, &vb, &vbOff);
				vkd.CmdBindIndexBuffer(frameCmdBuf, ib, ibOff, indices->is32Bit() ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
				vkd.CmdDrawIndexed(frameCmdBuf, indices->getNumIndices(), 1, 0, 0, 0);
			}
			return;
		}

		stencilTestEnabled = true;
		bDrawingShadowVolumes = true;

		const cullType_e passCulls[2] = { st.resolveCullType(CT_BACK_SIDED, false), st.resolveCullType(CT_FRONT_SIDED, false) };
		const VkStencilOp passOps[2] = { VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP };
		for (u32 pass = 0; pass < 2; pass++) {
			vkPipelineKey_s k;
			memset(&k, 0, sizeof(k));
			k.rpFamily = (u8)activeRpFamily;
			k.shaderType = (u8)RB_SHADER_DEPTH_PASS;
			k.vertLayout = (u8)VK_VLAYOUT_SHADOW;
			k.topology = (u8)VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
			k.polygonMode = (u8)VK_POLYGON_MODE_FILL;
			k.cullMode = (passCulls[pass] == CT_BACK_SIDED) ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT;
			k.depthTest = 1;
			k.depthWrite = 0;
			k.depthCompare = (u8)VK_COMPARE_OP_LESS;
			k.stencilTest = 1;
			k.stencilCompare = (u8)VK_COMPARE_OP_ALWAYS;
			k.stencilDepthFailOp = (u8)passOps[pass];
			k.colorWriteMask = 0;

			VkPipeline p = getOrCreatePipeline(k);
			if (p != VK_NULL_HANDLE) {
				vkd.CmdBindPipeline(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
				applyViewportAndScissor(st.viewPortWidth, st.viewPortHeight, 0.f, 1.f);
				vkd.CmdSetDepthBias(frameCmdBuf, 0.f, 0.f, 0.f);
				vkd.CmdBindDescriptorSets(frameCmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &ds, 1, &dynOff);
				vkd.CmdBindVertexBuffers(frameCmdBuf, 0, 1, &vb, &vbOff);
				vkd.CmdBindIndexBuffer(frameCmdBuf, ib, ibOff, indices->is32Bit() ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
				vkd.CmdDrawIndexed(frameCmdBuf, indices->getNumIndices(), 1, 0, 0, 0);
			}
		}
	}

	virtual void drawCapsuleZ(const float *xyz, float h, float w) {
		RB_BuildCapsuleZMesh(xyz, h, w, procVerts, procIndices);
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (!bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) {
			drawIndexed3DBuffers(procVerts, procIndices);
		}
	}
	virtual void drawBoxHalfSizes(const float *halfSizes) {
		RB_BuildBoxMesh(halfSizes, procVerts, procIndices);
		rbEvaluatedStage_s desc;
		RB_EvaluateSimple3DDraw(st, 0, RB_SHADER_GENERIC, desc);
		if (!bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) {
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
		if (!bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) {
			drawIndexed3DBuffers(procVerts, procIndices);
		}
	}
	virtual void drawWindingTextured(const vec3_c *p, const vec2_c *tc, u32 numPoints, u32 stride) {
		RB_BuildWindingMesh(p, tc, numPoints, stride, sizeof(vec2_c), procVerts, procIndices);
		drawElements(procVerts, procIndices);
	}

	virtual occlusionQueryAPI_i *allocOcclusionQuery() {
		if (device == 0) return 0;
		vkOcclusionQuery_c *q = new vkOcclusionQuery_c(this);
		if (q->initQuery()) {
			delete q;
			return 0;
		}
		return q;
	}

	virtual byte *getScreenShotRGB(u32 *w, u32 *h) const {
		if (device == 0 || !swapTransferSrcSupported || swapImages.size() == 0) return 0;
		rbVulkan_c *self = const_cast<rbVulkan_c *>(this);

		const u32 outW = winWidth;
		const u32 outH = winHeight;
		vkBufferObj_s readBuf;
		if (self->createBufferObj((VkDeviceSize)outW * outH * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, readBuf, true)) {
			return 0;
		}

		VkBufferImageCopy region;
		memset(&region, 0, sizeof(region));
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.imageSubresource.layerCount = 1;
		region.imageExtent.width = outW;
		region.imageExtent.height = outH;
		region.imageExtent.depth = 1;

		if (inFrameRecording) {
			// Flush all recorded 3D+2D frame commands right before endFrame() presents
			self->endActiveRenderPass();
			VkImage img = swapImages[curImageIndex];
			self->recordImageBarrier(frameCmdBuf, img, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
			vkd.CmdCopyImageToBuffer(frameCmdBuf, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readBuf.buf, 1, &region);
			self->recordImageBarrier(frameCmdBuf, img, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
			vkd.EndCommandBuffer(frameCmdBuf);

			VkFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
			VkSubmitInfo si;
			memset(&si, 0, sizeof(si));
			si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			if (imageWaitPending) {
				si.waitSemaphoreCount = 1;
				si.pWaitSemaphores = &imageAvailableSem;
				si.pWaitDstStageMask = &waitStage;
				self->imageWaitPending = false;
			}
			si.commandBufferCount = 1;
			si.pCommandBuffers = &frameCmdBuf;
			vkd.QueueSubmit(graphicsQueue, 1, &si, frameFence);
			vkd.WaitForFences(device, 1, &frameFence, VK_TRUE, ~0ULL);
			vkd.ResetFences(device, 1, &frameFence);

			// Re-open frameCmdBuf so endFrame() can transition to PRESENT_SRC_KHR and present seamlessly
			vkd.ResetCommandBuffer(frameCmdBuf, 0);
			VkCommandBufferBeginInfo bi;
			memset(&bi, 0, sizeof(bi));
			bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
			bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
			vkd.BeginCommandBuffer(frameCmdBuf, &bi);
		} else {
			VkImage img = swapImages[lastPresentedImageIndex];
			VkCommandBuffer cb = self->beginSingleTimeCommands();
			self->recordImageBarrier(cb, img, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
				VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
				VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
			vkd.CmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readBuf.buf, 1, &region);
			self->recordImageBarrier(cb, img, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
				VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
			self->endSingleTimeCommands(cb);
		}

		const bool isBGRA = (swapFormat == VK_FORMAT_B8G8R8A8_UNORM || swapFormat == VK_FORMAT_B8G8R8A8_SRGB);
		byte *rgb = RB_AllocBottomUpRGBFromTopDown32(readBuf.mapped, outW * 4, outW, outH, isBGRA);
		self->destroyBufferObj(readBuf);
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
		if (device == 0 || data == 0 || w == 0 || h == 0) {
			out->setInternalHandleV(0);
			return;
		}
		if (out->getInternalHandleV()) {
			freeTextureData(out);
		}
		vkTextureObj_s *tex = uploadMipmapped2D(data, w, h);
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
		vkTextureObj_s *t = (vkTextureObj_s *)tex->getInternalHandleV();
		if (t) {
			if (device) vkd.DeviceWaitIdle(device);
			destroyTextureObj(*t);
			delete t;
			tex->setInternalHandleV(0);
		}
	}

	virtual bool readTextureDataRGBA(textureAPI_i *tex, byte *out) {
		if (tex == 0 || out == 0 || device == 0) return true;
		vkTextureObj_s *t = (vkTextureObj_s *)tex->getInternalHandleV();
		if (t == 0 || t->image == VK_NULL_HANDLE || t->w == 0 || t->h == 0) return true;

		vkBufferObj_s readBuf;
		if (createBufferObj((VkDeviceSize)t->w * t->h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, readBuf, true)) {
			return true;
		}

		VkCommandBuffer cb = beginSingleTimeCommands();
		recordImageBarrier(cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, t->mipLevels, 1,
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

		VkBufferImageCopy region;
		memset(&region, 0, sizeof(region));
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.imageSubresource.mipLevel = 0;
		region.imageSubresource.layerCount = 1;
		region.imageExtent.width = t->w;
		region.imageExtent.height = t->h;
		region.imageExtent.depth = 1;
		vkd.CmdCopyImageToBuffer(cb, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readBuf.buf, 1, &region);

		recordImageBarrier(cb, t->image, VK_IMAGE_ASPECT_COLOR_BIT, t->mipLevels, 1,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
		endSingleTimeCommands(cb);

		memcpy(out, readBuf.mapped, (size_t)t->w * t->h * 4);
		destroyBufferObj(readBuf);
		return false;
	}

	virtual bool setTextureDataRGBA(textureAPI_i *tex, byte *in) {
		if (tex == 0 || in == 0) return true;
		uploadTextureRGBA(tex, in, tex->getWidth(), tex->getHeight());
		return tex->getInternalHandleV() == 0;
	}

	virtual bool uploadCubeMap(cubeMapAPI_i *out, const imageData_s *in) {
		if (out == 0 || in == 0 || device == 0) return true;
		if (out->getInternalHandleV()) {
			freeCubeMap(out);
		}
		vkTextureObj_s *cube = uploadMipmappedCube(in);
		if (cube == 0) return true;
		out->setInternalHandleV(cube);
		return false;
	}

	virtual void freeCubeMap(cubeMapAPI_i *cm) {
		if (cm == 0) return;
		vkTextureObj_s *cube = (vkTextureObj_s *)cm->getInternalHandleV();
		if (cube) {
			if (device) vkd.DeviceWaitIdle(device);
			destroyTextureObj(*cube);
			delete cube;
			cm->setInternalHandleV(0);
		}
	}

	virtual bool createVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || device == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyVBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;
		vkBufferObj_s *b = new vkBufferObj_s();
		if (createBufferObj(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, *b, true)) {
			delete b;
			return true;
		}
		memcpy(b->mapped, ptr->getArray(), bytes);
		vkd.UnmapMemory(device, b->mem);
		b->mapped = 0;
		ptr->setInternalHandleVoid(b);
		return false;
	}

	virtual bool destroyVBO(rVertexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		vkBufferObj_s *b = (vkBufferObj_s *)ptr->getInternalHandleVoid();
		if (device) vkd.DeviceWaitIdle(device);
		destroyBufferObj(*b);
		delete b;
		ptr->setInternalHandleVoid(0);
		return false;
	}

	virtual bool createIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || device == 0) return true;
		if (ptr->getInternalHandleVoid()) {
			destroyIBO(ptr);
		}
		const u32 bytes = ptr->getSizeInBytes();
		if (bytes == 0) return false;
		vkBufferObj_s *b = new vkBufferObj_s();
		if (createBufferObj(bytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, *b, true)) {
			delete b;
			return true;
		}
		memcpy(b->mapped, ptr->getArray(), bytes);
		vkd.UnmapMemory(device, b->mem);
		b->mapped = 0;
		ptr->setInternalHandleVoid(b);
		return false;
	}

	virtual bool destroyIBO(rIndexBuffer_c *ptr) {
		if (ptr == 0 || ptr->getInternalHandleVoid() == 0) return false;
		vkBufferObj_s *b = (vkBufferObj_s *)ptr->getInternalHandleVoid();
		if (device) vkd.DeviceWaitIdle(device);
		destroyBufferObj(*b);
		delete b;
		ptr->setInternalHandleVoid(0);
		return false;
	}

	bool createRenderPassPair(VkFormat colorFmt, bool hasDepth, bool loadExisting, VkRenderPass &outRp) {
		VkAttachmentDescription atts[2];
		memset(atts, 0, sizeof(atts));
		atts[0].format = colorFmt;
		atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
		atts[0].loadOp = loadExisting ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
		atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		atts[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		atts[0].initialLayout = loadExisting ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
		atts[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

		if (hasDepth) {
			atts[1].format = depthFormat;
			atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
			atts[1].loadOp = loadExisting ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
			atts[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			atts[1].stencilLoadOp = loadExisting ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
			atts[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
			atts[1].initialLayout = loadExisting ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
			atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		}

		VkAttachmentReference colorRef = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
		VkAttachmentReference depthRef = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };

		VkSubpassDescription subpass;
		memset(&subpass, 0, sizeof(subpass));
		subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		subpass.colorAttachmentCount = 1;
		subpass.pColorAttachments = &colorRef;
		subpass.pDepthStencilAttachment = hasDepth ? &depthRef : 0;

		VkSubpassDependency dep;
		memset(&dep, 0, sizeof(dep));
		dep.srcSubpass = VK_SUBPASS_EXTERNAL;
		dep.dstSubpass = 0;
		dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
		dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
		dep.srcAccessMask = 0;
		dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | (hasDepth ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : 0);

		VkRenderPassCreateInfo rpci;
		memset(&rpci, 0, sizeof(rpci));
		rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
		rpci.attachmentCount = hasDepth ? 2 : 1;
		rpci.pAttachments = atts;
		rpci.subpassCount = 1;
		rpci.pSubpasses = &subpass;
		rpci.dependencyCount = 1;
		rpci.pDependencies = &dep;

		return vkd.CreateRenderPass(device, &rpci, 0, &outRp) != VK_SUCCESS;
	}

	virtual void init(bool bCreateWindow) {
		QIO_PROFILE_SCOPE("Vulkan.Init", g_core->Milliseconds);
		if (backendInitialized) return;
		AUTOCVAR_RegisterAutoCvars();

		if (bCreateWindow) {
			g_sharedSDLAPI->init();
		}
		winWidth = g_sharedSDLAPI->getWinWidth();
		winHeight = g_sharedSDLAPI->getWinHeigth();
		if (winWidth == 0) winWidth = 640;
		if (winHeight == 0) winHeight = 480;

		if (VK_LoadLibrary()) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Could not load Vulkan runtime library (vulkan-1.dll / libvulkan)");
			return;
		}

		VkApplicationInfo appInfo;
		memset(&appInfo, 0, sizeof(appInfo));
		appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		appInfo.pApplicationName = "Qio";
		appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
		appInfo.pEngineName = "QioEngine";
		appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
		appInfo.apiVersion = VK_API_VERSION_1_0;

#ifdef _WIN32
		const char *instExts[] = { "VK_KHR_surface", "VK_KHR_win32_surface" };
		const u32 numInstExts = 2;
#else
		const char *instExts[] = { "VK_KHR_surface" };
		const u32 numInstExts = 1;
#endif

		VkInstanceCreateInfo ici;
		memset(&ici, 0, sizeof(ici));
		ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		ici.pApplicationInfo = &appInfo;
		ici.enabledExtensionCount = numInstExts;
		ici.ppEnabledExtensionNames = instExts;

		VkResult vr = vkd.CreateInstance(&ici, 0, &instance);
		if (vr != VK_SUCCESS || instance == 0) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: vkCreateInstance failed (%d)", (int)vr);
			return;
		}
		if (VK_LoadInstanceFunctions(instance)) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to resolve Vulkan instance functions");
			return;
		}

#ifdef _WIN32
		hWnd = (HWND)g_sharedSDLAPI->getWindowHandle();
		if (hWnd == 0) hWnd = GetActiveWindow();
		VkWin32SurfaceCreateInfoKHR sci;
		memset(&sci, 0, sizeof(sci));
		sci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
		sci.hinstance = GetModuleHandleA(0);
		sci.hwnd = hWnd;
		vr = vkd.CreateWin32SurfaceKHR(instance, &sci, 0, &surface);
		if (vr != VK_SUCCESS || surface == VK_NULL_HANDLE) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: vkCreateWin32SurfaceKHR failed (%d)", (int)vr);
			return;
		}
#endif

		u32 gpuCount = 0;
		vkd.EnumeratePhysicalDevices(instance, &gpuCount, 0);
		if (gpuCount == 0) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: No Vulkan physical devices found");
			return;
		}
		arraySTD_c<VkPhysicalDevice> gpus;
		gpus.resize(gpuCount);
		vkd.EnumeratePhysicalDevices(instance, &gpuCount, gpus.getArray());

		bool foundQueue = false;
		for (u32 g = 0; g < gpuCount && !foundQueue; g++) {
			u32 qfCount = 0;
			vkd.GetPhysicalDeviceQueueFamilyProperties(gpus[g], &qfCount, 0);
			arraySTD_c<VkQueueFamilyProperties> qfs;
			qfs.resize(qfCount);
			vkd.GetPhysicalDeviceQueueFamilyProperties(gpus[g], &qfCount, qfs.getArray());
			for (u32 q = 0; q < qfCount; q++) {
				VkBool32 presentSupport = VK_FALSE;
				vkd.GetPhysicalDeviceSurfaceSupportKHR(gpus[g], q, surface, &presentSupport);
				if ((qfs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presentSupport) {
					physDev = gpus[g];
					graphicsQueueFamily = q;
					foundQueue = true;
					break;
				}
			}
		}
		if (!foundQueue || physDev == 0) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: No Vulkan queue family supporting graphics + present");
			return;
		}

		VkPhysicalDeviceProperties devProps;
		memset(&devProps, 0, sizeof(devProps));
		vkd.GetPhysicalDeviceProperties(physDev, &devProps);
		vkd.GetPhysicalDeviceMemoryProperties(physDev, &memProps);

		VkPhysicalDeviceFeatures supFeatures;
		memset(&supFeatures, 0, sizeof(supFeatures));
		vkd.GetPhysicalDeviceFeatures(physDev, &supFeatures);
		VkPhysicalDeviceFeatures reqFeatures;
		memset(&reqFeatures, 0, sizeof(reqFeatures));
		if (supFeatures.fillModeNonSolid) {
			reqFeatures.fillModeNonSolid = VK_TRUE;
			fillModeNonSolidSupported = true;
		}
		if (supFeatures.fullDrawIndexUint32) {
			reqFeatures.fullDrawIndexUint32 = VK_TRUE;
		}

		VkFormatProperties fp;
		memset(&fp, 0, sizeof(fp));
		vkd.GetPhysicalDeviceFormatProperties(physDev, VK_FORMAT_D24_UNORM_S8_UINT, &fp);
		if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			depthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
		} else {
			depthFormat = VK_FORMAT_D32_SFLOAT_S8_UINT;
		}

		float qPrio = 1.0f;
		VkDeviceQueueCreateInfo dqci;
		memset(&dqci, 0, sizeof(dqci));
		dqci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		dqci.queueFamilyIndex = graphicsQueueFamily;
		dqci.queueCount = 1;
		dqci.pQueuePriorities = &qPrio;

		const char *devExts[] = { "VK_KHR_swapchain" };
		VkDeviceCreateInfo dci;
		memset(&dci, 0, sizeof(dci));
		dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
		dci.queueCreateInfoCount = 1;
		dci.pQueueCreateInfos = &dqci;
		dci.enabledExtensionCount = 1;
		dci.ppEnabledExtensionNames = devExts;
		dci.pEnabledFeatures = &reqFeatures;

		vr = vkd.CreateDevice(physDev, &dci, 0, &device);
		if (vr != VK_SUCCESS || device == 0) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: vkCreateDevice failed (%d)", (int)vr);
			return;
		}
		if (VK_LoadDeviceFunctions(device)) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to resolve Vulkan device functions");
			return;
		}
		vkd.GetDeviceQueue(device, graphicsQueueFamily, 0, &graphicsQueue);

		// Swapchain setup
		VkSurfaceCapabilitiesKHR surfCaps;
		memset(&surfCaps, 0, sizeof(surfCaps));
		vkd.GetPhysicalDeviceSurfaceCapabilitiesKHR(physDev, surface, &surfCaps);

		u32 fmtCount = 0;
		vkd.GetPhysicalDeviceSurfaceFormatsKHR(physDev, surface, &fmtCount, 0);
		arraySTD_c<VkSurfaceFormatKHR> surfFmts;
		surfFmts.resize(fmtCount ? fmtCount : 1);
		if (fmtCount > 0) {
			vkd.GetPhysicalDeviceSurfaceFormatsKHR(physDev, surface, &fmtCount, surfFmts.getArray());
		}
		VkColorSpaceKHR swapColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
		swapFormat = VK_FORMAT_B8G8R8A8_UNORM;
		if (fmtCount > 0 && surfFmts[0].format != VK_FORMAT_UNDEFINED) {
			swapFormat = surfFmts[0].format;
			swapColorSpace = surfFmts[0].colorSpace;
			for (u32 i = 0; i < fmtCount; i++) {
				if (surfFmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || surfFmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
					swapFormat = surfFmts[i].format;
					swapColorSpace = surfFmts[i].colorSpace;
					break;
				}
			}
		}

		if (surfCaps.currentExtent.width != 0xFFFFFFFFu && surfCaps.currentExtent.width > 0 && surfCaps.currentExtent.height > 0) {
			winWidth = surfCaps.currentExtent.width;
			winHeight = surfCaps.currentExtent.height;
		}

		u32 pmCount = 0;
		vkd.GetPhysicalDeviceSurfacePresentModesKHR(physDev, surface, &pmCount, 0);
		arraySTD_c<VkPresentModeKHR> pModes;
		pModes.resize(pmCount ? pmCount : 1);
		if (pmCount > 0) {
			vkd.GetPhysicalDeviceSurfacePresentModesKHR(physDev, surface, &pmCount, pModes.getArray());
		}
		VkPresentModeKHR chosenPM = VK_PRESENT_MODE_FIFO_KHR;
		for (u32 i = 0; i < pmCount; i++) {
			if (pModes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) {
				chosenPM = VK_PRESENT_MODE_IMMEDIATE_KHR;
				break;
			}
			if (pModes[i] == VK_PRESENT_MODE_MAILBOX_KHR) {
				chosenPM = VK_PRESENT_MODE_MAILBOX_KHR;
			}
		}

		u32 imgCount = surfCaps.minImageCount + 1;
		if (surfCaps.maxImageCount > 0 && imgCount > surfCaps.maxImageCount) {
			imgCount = surfCaps.maxImageCount;
		}
		swapTransferSrcSupported = (surfCaps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;

		VkSwapchainCreateInfoKHR swci;
		memset(&swci, 0, sizeof(swci));
		swci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
		swci.surface = surface;
		swci.minImageCount = imgCount;
		swci.imageFormat = swapFormat;
		swci.imageColorSpace = swapColorSpace;
		swci.imageExtent.width = winWidth;
		swci.imageExtent.height = winHeight;
		swci.imageArrayLayers = 1;
		swci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (swapTransferSrcSupported ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
		swci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
		swci.preTransform = (surfCaps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
			? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : surfCaps.currentTransform;
		swci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
		swci.presentMode = chosenPM;
		swci.clipped = VK_TRUE;

		vr = vkd.CreateSwapchainKHR(device, &swci, 0, &swapchain);
		if (vr != VK_SUCCESS || swapchain == VK_NULL_HANDLE) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: vkCreateSwapchainKHR failed (%d)", (int)vr);
			return;
		}

		if (createRenderPassPair(swapFormat, true, false, mainRpClear) ||
			createRenderPassPair(swapFormat, true, true, mainRpLoad) ||
			createRenderPassPair(swapFormat, false, false, postRpClear) ||
			createRenderPassPair(VK_FORMAT_R32_SFLOAT, true, false, shadowRpClear)) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to create Vulkan render passes");
			return;
		}

		if (createImageObj(winWidth, winHeight, 1, 1, depthFormat, 0,
			VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
			VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, VK_IMAGE_VIEW_TYPE_2D, mainDepth)) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to create main depth-stencil image");
			return;
		}

		u32 actualSwapCount = 0;
		vkd.GetSwapchainImagesKHR(device, swapchain, &actualSwapCount, 0);
		swapImages.resize(actualSwapCount);
		swapViews.resize(actualSwapCount);
		swapFramebuffers.resize(actualSwapCount);
		vkd.GetSwapchainImagesKHR(device, swapchain, &actualSwapCount, swapImages.getArray());

		for (u32 i = 0; i < actualSwapCount; i++) {
			VkImageViewCreateInfo ivci;
			memset(&ivci, 0, sizeof(ivci));
			ivci.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
			ivci.image = swapImages[i];
			ivci.viewType = VK_IMAGE_VIEW_TYPE_2D;
			ivci.format = swapFormat;
			ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			ivci.subresourceRange.levelCount = 1;
			ivci.subresourceRange.layerCount = 1;
			vkd.CreateImageView(device, &ivci, 0, &swapViews[i]);

			VkImageView attViews[2] = { swapViews[i], mainDepth.view };
			VkFramebufferCreateInfo fbci;
			memset(&fbci, 0, sizeof(fbci));
			fbci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
			fbci.renderPass = mainRpClear;
			fbci.attachmentCount = 2;
			fbci.pAttachments = attViews;
			fbci.width = winWidth;
			fbci.height = winHeight;
			fbci.layers = 1;
			vkd.CreateFramebuffer(device, &fbci, 0, &swapFramebuffers[i]);
		}

		// Command pools, frame command buffer, and sync primitives
		VkCommandPoolCreateInfo cpci;
		memset(&cpci, 0, sizeof(cpci));
		cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		cpci.queueFamilyIndex = graphicsQueueFamily;
		vkd.CreateCommandPool(device, &cpci, 0, &frameCmdPool);
		vkd.CreateCommandPool(device, &cpci, 0, &uploadCmdPool);

		VkCommandBufferAllocateInfo cbai;
		memset(&cbai, 0, sizeof(cbai));
		cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		cbai.commandPool = frameCmdPool;
		cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		cbai.commandBufferCount = 1;
		vkd.AllocateCommandBuffers(device, &cbai, &frameCmdBuf);

		VkSemaphoreCreateInfo semci;
		memset(&semci, 0, sizeof(semci));
		semci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		vkd.CreateSemaphore(device, &semci, 0, &imageAvailableSem);
		vkd.CreateSemaphore(device, &semci, 0, &renderFinishedSem);

		VkFenceCreateInfo fenci;
		memset(&fenci, 0, sizeof(fenci));
		fenci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		vkd.CreateFence(device, &fenci, 0, &frameFence);

		// Descriptor set layout & pipeline layout (binding 0 = dynamic UBO, bindings 1..13 = combined image samplers)
		VkDescriptorSetLayoutBinding bindings[1 + RB_NUM_TEXSLOTS];
		memset(bindings, 0, sizeof(bindings));
		bindings[0].binding = 0;
		bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
		bindings[0].descriptorCount = 1;
		bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		for (u32 i = 0; i < RB_NUM_TEXSLOTS; i++) {
			bindings[1 + i].binding = 1 + i;
			bindings[1 + i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			bindings[1 + i].descriptorCount = 1;
			bindings[1 + i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
		}
		VkDescriptorSetLayoutCreateInfo dslci;
		memset(&dslci, 0, sizeof(dslci));
		dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		dslci.bindingCount = 1 + RB_NUM_TEXSLOTS;
		dslci.pBindings = bindings;
		vkd.CreateDescriptorSetLayout(device, &dslci, 0, &descSetLayout);

		VkPipelineLayoutCreateInfo plci;
		memset(&plci, 0, sizeof(plci));
		plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		plci.setLayoutCount = 1;
		plci.pSetLayouts = &descSetLayout;
		vkd.CreatePipelineLayout(device, &plci, 0, &pipelineLayout);

		// Samplers
		VkSamplerCreateInfo sampci;
		memset(&sampci, 0, sizeof(sampci));
		sampci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
		sampci.magFilter = VK_FILTER_LINEAR;
		sampci.minFilter = VK_FILTER_LINEAR;
		sampci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
		sampci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
		sampci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
		sampci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
		sampci.maxAnisotropy = 1.0f;
		sampci.maxLod = VK_LOD_CLAMP_NONE;
		vkd.CreateSampler(device, &sampci, 0, &sampLinearWrap);

		sampci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sampci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sampci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		vkd.CreateSampler(device, &sampci, 0, &sampLinearClamp);

		sampci.magFilter = VK_FILTER_NEAREST;
		sampci.minFilter = VK_FILTER_NEAREST;
		sampci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
		vkd.CreateSampler(device, &sampci, 0, &sampPointClamp);

		// Uniform arena & fallback white 2D + Cube textures
		if (createBufferObj(VK_UNIFORM_ARENA_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uniformArena, true)) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to allocate dynamic uniform arena");
			return;
		}
		byte whitePx[4] = { 255, 255, 255, 255 };
		whiteTex2D = uploadMipmapped2D(whitePx, 1, 1);
		imageData_s whiteFaces[6];
		for (u32 f = 0; f < 6; f++) {
			whiteFaces[f].w = 1;
			whiteFaces[f].h = 1;
			whiteFaces[f].pic = whitePx;
		}
		whiteTexCube = uploadMipmappedCube(whiteFaces);
		if (whiteTex2D == 0 || whiteTexCube == 0) {
			g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to create fallback white textures");
			return;
		}

		// Pre-validate all 7 SPIR-V shader modules right at startup
		for (u32 s = 0; s < RB_NUM_SHADER_TYPES; s++) {
			if (ensureShaderModulesLoaded((rbShaderType_e)s)) {
				g_core->Error(ERR_FATAL, "rbVulkan_c::init: Failed to load SPIR-V shader family %u", s);
				return;
			}
		}

		st.initDefaults(RB_CLIP_VULKAN, winWidth, winHeight);

		gpuInfoString = "Vulkan 1.0 (SPIR-V 1.0)\nDevice: ";
		gpuInfoString.append(devProps.deviceName);
		gpuInfoString.append("\n");
		g_core->Print("VULKAN_RENDERER: %s (API %u.%u.%u)\n",
			devProps.deviceName,
			(devProps.apiVersion >> 22) & 0x3FFu,
			(devProps.apiVersion >> 12) & 0x3FFu,
			devProps.apiVersion & 0xFFFu);

		backendInitialized = true;
	}

	virtual void shutdown(bool destroyWindow) {
		if (!backendInitialized) return;
		AUTOCVAR_UnregisterAutoCvars();

		if (device) {
			vkd.DeviceWaitIdle(device);

			for (u32 i = 0; i < 3; i++) destroyOffscreenTarget(sunShadowRT[i]);
			destroyOffscreenTarget(spotShadowRT);
			for (u32 i = 0; i < 6; i++) destroyOffscreenTarget(pointShadowRT[i]);
			destroyOffscreenTarget(screenRT);
			destroyOffscreenTarget(screenRT2);
			destroyOffscreenTarget(quarterRT);

			for (u32 i = 0; i < pipelineCache.size(); i++) {
				if (pipelineCache[i].pipeline != VK_NULL_HANDLE) vkd.DestroyPipeline(device, pipelineCache[i].pipeline, 0);
			}
			pipelineCache.clear();
			for (u32 i = 0; i < RB_NUM_SHADER_TYPES; i++) {
				if (vsModules[i] != VK_NULL_HANDLE) { vkd.DestroyShaderModule(device, vsModules[i], 0); vsModules[i] = VK_NULL_HANDLE; }
				if (fsModules[i] != VK_NULL_HANDLE) { vkd.DestroyShaderModule(device, fsModules[i], 0); fsModules[i] = VK_NULL_HANDLE; }
			}

			for (u32 i = 0; i < descPools.size(); i++) {
				vkd.DestroyDescriptorPool(device, descPools[i], 0);
			}
			descPools.clear();

			for (u32 i = 0; i < dynGeomChunks.size(); i++) {
				destroyBufferObj(dynGeomChunks[i]);
			}
			dynGeomChunks.clear();
			destroyBufferObj(uniformArena);

			if (whiteTexCube) { destroyTextureObj(*whiteTexCube); delete whiteTexCube; whiteTexCube = 0; }
			if (whiteTex2D)   { destroyTextureObj(*whiteTex2D);   delete whiteTex2D;   whiteTex2D = 0;   }

			if (sampPointClamp != VK_NULL_HANDLE)  { vkd.DestroySampler(device, sampPointClamp, 0);  sampPointClamp = VK_NULL_HANDLE;  }
			if (sampLinearClamp != VK_NULL_HANDLE) { vkd.DestroySampler(device, sampLinearClamp, 0); sampLinearClamp = VK_NULL_HANDLE; }
			if (sampLinearWrap != VK_NULL_HANDLE)  { vkd.DestroySampler(device, sampLinearWrap, 0);  sampLinearWrap = VK_NULL_HANDLE;  }

			if (pipelineLayout != VK_NULL_HANDLE) { vkd.DestroyPipelineLayout(device, pipelineLayout, 0); pipelineLayout = VK_NULL_HANDLE; }
			if (descSetLayout != VK_NULL_HANDLE)  { vkd.DestroyDescriptorSetLayout(device, descSetLayout, 0); descSetLayout = VK_NULL_HANDLE; }

			if (frameFence != VK_NULL_HANDLE)        { vkd.DestroyFence(device, frameFence, 0); frameFence = VK_NULL_HANDLE; }
			if (renderFinishedSem != VK_NULL_HANDLE) { vkd.DestroySemaphore(device, renderFinishedSem, 0); renderFinishedSem = VK_NULL_HANDLE; }
			if (imageAvailableSem != VK_NULL_HANDLE) { vkd.DestroySemaphore(device, imageAvailableSem, 0); imageAvailableSem = VK_NULL_HANDLE; }
			if (uploadCmdPool != VK_NULL_HANDLE)     { vkd.DestroyCommandPool(device, uploadCmdPool, 0); uploadCmdPool = VK_NULL_HANDLE; }
			if (frameCmdPool != VK_NULL_HANDLE)      { vkd.DestroyCommandPool(device, frameCmdPool, 0); frameCmdPool = VK_NULL_HANDLE; }

			for (u32 i = 0; i < swapFramebuffers.size(); i++) {
				if (swapFramebuffers[i] != VK_NULL_HANDLE) vkd.DestroyFramebuffer(device, swapFramebuffers[i], 0);
			}
			swapFramebuffers.clear();
			for (u32 i = 0; i < swapViews.size(); i++) {
				if (swapViews[i] != VK_NULL_HANDLE) vkd.DestroyImageView(device, swapViews[i], 0);
			}
			swapViews.clear();
			swapImages.clear();
			destroyTextureObj(mainDepth);

			if (shadowRpClear != VK_NULL_HANDLE) { vkd.DestroyRenderPass(device, shadowRpClear, 0); shadowRpClear = VK_NULL_HANDLE; }
			if (postRpClear != VK_NULL_HANDLE)   { vkd.DestroyRenderPass(device, postRpClear, 0);   postRpClear = VK_NULL_HANDLE;   }
			if (mainRpLoad != VK_NULL_HANDLE)    { vkd.DestroyRenderPass(device, mainRpLoad, 0);    mainRpLoad = VK_NULL_HANDLE;    }
			if (mainRpClear != VK_NULL_HANDLE)   { vkd.DestroyRenderPass(device, mainRpClear, 0);   mainRpClear = VK_NULL_HANDLE;   }

			if (swapchain != VK_NULL_HANDLE) { vkd.DestroySwapchainKHR(device, swapchain, 0); swapchain = VK_NULL_HANDLE; }
			vkd.DestroyDevice(device, 0);
			device = 0;
		}
		if (instance) {
			if (surface != VK_NULL_HANDLE) {
				vkd.DestroySurfaceKHR(instance, surface, 0);
				surface = VK_NULL_HANDLE;
			}
			vkd.DestroyInstance(instance, 0);
			instance = 0;
		}
		VK_UnloadLibrary();

		if (destroyWindow && g_sharedSDLAPI) {
			g_sharedSDLAPI->shutdown();
		}
		backendInitialized = false;
	}
};

vkOcclusionQuery_c::vkOcclusionQuery_c(rbVulkan_c *inOwner) : pool(VK_NULL_HANDLE), owner(inOwner), hasRecordedResult(false), lastResult(0xffffffffu) {}
vkOcclusionQuery_c::~vkOcclusionQuery_c() {
	if (pool != VK_NULL_HANDLE && owner && owner->device) {
		vkd.DeviceWaitIdle(owner->device);
		vkd.DestroyQueryPool(owner->device, pool, 0);
		pool = VK_NULL_HANDLE;
	}
}
bool vkOcclusionQuery_c::initQuery() {
	if (owner == 0 || owner->device == 0) return true;
	VkQueryPoolCreateInfo qpci;
	memset(&qpci, 0, sizeof(qpci));
	qpci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	qpci.queryType = VK_QUERY_TYPE_OCCLUSION;
	qpci.queryCount = 1;
	return vkd.CreateQueryPool(owner->device, &qpci, 0, &pool) != VK_SUCCESS;
}
void vkOcclusionQuery_c::assignSphereQuery(const vec3_c &center, float radius) {
	if (pool == VK_NULL_HANDLE || owner == 0 || !owner->inFrameRecording || !owner->inRenderPass) return;
	owner->stopDrawingShadowVolumes();

	// Vulkan 1.0 requires vkCmdResetQueryPool outside an active render pass instance
	const bool wasMain = (owner->activeRpFamily == VK_RPFAMILY_MAIN);
	if (!wasMain) return;
	owner->endActiveRenderPass();
	vkd.CmdResetQueryPool(owner->frameCmdBuf, pool, 0, 1);
	owner->bindActiveMainTarget(false);

	const rVertexBuffer_c *sphereVB = 0;
	const rIndexBuffer_c *sphereIB = 0;
	RB_GetTransformedSphereMesh(center, radius, 12, 12, &sphereVB, &sphereIB);

	rbEvaluatedStage_s desc;
	RB_EvaluateSimple3DDraw(owner->st, 0, RB_SHADER_DEPTH_PASS, desc);
	desc.colorMask[0] = desc.colorMask[1] = desc.colorMask[2] = desc.colorMask[3] = false;
	desc.depthWrite = false;
	desc.cullType = CT_TWO_SIDED;
	if (owner->bindStageAndPipeline(desc, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_VLAYOUT_3D)) return;

	vkd.CmdBeginQuery(owner->frameCmdBuf, pool, 0, 0);
	owner->drawIndexed3DBuffers(*sphereVB, *sphereIB);
	vkd.CmdEndQuery(owner->frameCmdBuf, pool, 0);
	hasRecordedResult = true;
}
bool vkOcclusionQuery_c::isResultAvailable() const {
	if (!hasRecordedResult || pool == VK_NULL_HANDLE || owner == 0 || owner->device == 0) return true;
	if (owner->inFrameRecording) return false;
	vk_u64_t val = 0;
	VkResult r = vkd.GetQueryPoolResults(owner->device, pool, 0, 1, sizeof(val), &val, sizeof(val), VK_QUERY_RESULT_64_BIT);
	if (r == VK_SUCCESS) {
		lastResult = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
		return true;
	}
	return false;
}
u32 vkOcclusionQuery_c::getNumSamplesPassed() const {
	if (!hasRecordedResult || pool == VK_NULL_HANDLE || owner == 0 || owner->device == 0 || owner->inFrameRecording) return lastResult;
	vk_u64_t val = 0;
	if (vkd.GetQueryPoolResults(owner->device, pool, 0, 1, sizeof(val), &val, sizeof(val), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
		lastResult = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
	}
	return lastResult;
}
u32 vkOcclusionQuery_c::waitForLatestResult() const {
	if (!hasRecordedResult || pool == VK_NULL_HANDLE || owner == 0 || owner->device == 0 || owner->inFrameRecording) return lastResult;
	vk_u64_t val = 0;
	if (vkd.GetQueryPoolResults(owner->device, pool, 0, 1, sizeof(val), &val, sizeof(val), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS) {
		lastResult = (val > 0xffffffffULL) ? 0xffffffffu : (u32)val;
	}
	return lastResult;
}

static rbVulkan_c g_staticVulkanBackend;

void ShareAPIs(iFaceMgrAPI_i *iFMA) {
	g_iFaceMan = iFMA;

	g_iFaceMan->registerInterface((iFaceBase_i *)(void *)&g_staticVulkanBackend, RENDERER_BACKEND_API_IDENTSTR);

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
	return QMD_REF_BACKEND_VULKAN;
}
