/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// renderer-backends-test.cpp - Automated cross-backend regression suite covering:
//   1. rbUniformBuffer_s ABI & 16-byte layout
//   2. All 7 backend DLLs (GL, NULL, DX9, DX10, DX11, Vulkan, Metal) exports & ShareAPIs registration
//   3. DRY backEndShared unit checks (rbSharedState, rbImageUtils, rbProceduralMesh, rVert_c init)
//   4. Live D3DCompiler_47.dll compilation of unified HLSL across SM 3.0 (DX9), SM 4.0 (DX10), and SM 5.0 (DX11)
//   5. All 14 Vulkan SPIR-V binaries (.spv) header/structural checks + live NVIDIA/ICD vkCreateShaderModule validation
//   6. All 7 Apple Metal (.metal) shader translation units via MTL_LoadAndValidateMSLShader (+ negative rejection tests)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

#include <api/iFaceMgrAPI.h>
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <api/cvarAPI.h>
#include <api/rbAPI.h>

#include "../../code/renderer/backEndShared/rbUniformData.h"
#include "../../code/renderer/backEndShared/rbSharedState.h"
#include "../../code/renderer/backEndShared/rbImageUtils.h"
#include "../../code/renderer/backEndShared/rbProceduralMesh.h"
#include "../../code/renderer/backEndShared/rbD3DCompiler.h"
#include "../../code/renderer/backEndVulkan/vk_loader.h"
#include "../../code/renderer/backEndMetal/mtl_msl_validator.h"

rbAPI_i *rb = 0;
iFaceMgrAPI_i *g_iFaceMan = 0;
vfsAPI_s *g_vfs = 0;
coreAPI_s *g_core = 0;
cvarsAPI_s *g_cvars = 0;

qioModule_e IFM_GetCurModule() {
	return QMD_CORE;
}

static char g_baseQioDir[MAX_PATH] = "game/baseqio";
static char g_systemDir[MAX_PATH] = "game/system";
static int g_failures = 0;

#define CHECK_COND(expr, msg) \
	do { \
		if (!(expr)) { \
			printf("FAIL [%s:%d]: %s (%s)\n", __FILE__, __LINE__, (msg), #expr); \
			g_failures++; \
		} \
	} while (0)

static long TestVFS_ReadFile(const char *qpath, void **buffer) {
	if (qpath == 0) return -1;
	char fullPath[MAX_PATH * 2];
	sprintf(fullPath, "%s/%s", g_baseQioDir, qpath);
	FILE *fp = fopen(fullPath, "rb");
	if (!fp) return -1;
	fseek(fp, 0, SEEK_END);
	long sz = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (sz < 0) {
		fclose(fp);
		return -1;
	}
	if (buffer == 0) {
		fclose(fp);
		return sz;
	}
	byte *mem = (byte *)malloc((size_t)sz + 1);
	if (sz > 0) {
		fread(mem, 1, (size_t)sz, fp);
	}
	mem[sz] = 0;
	fclose(fp);
	*buffer = mem;
	return sz;
}

static void TestVFS_FreeFile(void *buffer) {
	if (buffer) free(buffer);
}

static void TestCore_Print(const char *fmt, ...) {
	(void)fmt;
}

static void TestCore_RedWarning(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	printf("  [CoreWarning] ");
	vprintf(fmt, ap);
	va_end(ap);
}

class testIFaceMgr_c : public iFaceMgrAPI_i {
public:
	iFaceBase_i *lastProvider;
	const char *lastIdent;
	qioModule_e lastModule;

	testIFaceMgr_c() : lastProvider(0), lastIdent(0), lastModule(QMD_CORE) {}

	virtual void registerInterface(iFaceBase_i *iFace, const char *iFaceName, qioModule_e module) {
		if (iFaceName && !strcmp(iFaceName, RENDERER_BACKEND_API_IDENTSTR)) {
			lastProvider = iFace;
			lastIdent = iFaceName;
			lastModule = module;
		}
	}
	virtual void unregisterModuleInterfaces(qioModule_e module) {
		(void)module;
	}
	virtual void registerIFaceUser(iFaceBase_i **iFaceUser, const char *iFaceName, qioModule_e module) {
		(void)iFaceUser;
		(void)iFaceName;
		(void)module;
	}
};

static void TestUniformLayout() {
	CHECK_COND(sizeof(rbUniformBuffer_s) == 960, "rbUniformBuffer_s must be 960 bytes (60 x 16)");
	CHECK_COND((offsetof(rbUniformBuffer_s, viewOrigin) % 16) == 0, "viewOrigin 16-byte aligned");
	CHECK_COND((offsetof(rbUniformBuffer_s, permFlags) % 16) == 0, "permFlags 16-byte aligned");
	CHECK_COND(offsetof(rbUniformBuffer_s, permFlags) == 59 * 16, "permFlags at vector index 59");
	CHECK_COND(RB_NUM_TEXSLOTS == 13, "RB_NUM_TEXSLOTS must equal 13");
	puts("PASS uniform buffer ABI & alignment checks");
}

static void TestAllSevenBackendDLLs() {
	struct expectedBackend_s {
		const char *dllName;
		qioModule_e expectedModule;
		backEndType_e expectedType;
	};
	static const expectedBackend_s kBackends[] = {
		{ "backendGLx86.dll",     QMD_REF_BACKEND_GL,     BET_GL     },
		{ "backendNULLx86.dll",   QMD_REF_BACKEND_NULL,   BET_NULL   },
		{ "backendDX9x86.dll",    QMD_REF_BACKEND_DX9,    BET_DX9    },
		{ "backendDX10x86.dll",   QMD_REF_BACKEND_DX10,   BET_DX10   },
		{ "backendDX11x86.dll",   QMD_REF_BACKEND_DX11,   BET_DX11   },
		{ "backendVulkanx86.dll", QMD_REF_BACKEND_VULKAN, BET_VULKAN },
		{ "backendMetalx86.dll",  QMD_REF_BACKEND_METAL,  BET_METAL  }
	};

	typedef void (*pfnShareAPIs_t)(iFaceMgrAPI_i *);
	typedef qioModule_e (*pfnGetCurModule_t)();

	// Add game/ directory to DLL search path for SDL.dll / glew32.dll dependencies of backendGLx86.dll
	char gameDir[MAX_PATH * 2];
	sprintf(gameDir, "%s/..", g_systemDir);
	SetDllDirectoryA(gameDir);

	const u32 count = (u32)(sizeof(kBackends) / sizeof(kBackends[0]));
	for (u32 i = 0; i < count; i++) {
		char dllPath[MAX_PATH * 2];
		sprintf(dllPath, "%s/%s", g_systemDir, kBackends[i].dllName);
		HMODULE hMod = LoadLibraryA(dllPath);
		CHECK_COND(hMod != 0, kBackends[i].dllName);
		if (!hMod) continue;

		pfnShareAPIs_t fnShare = (pfnShareAPIs_t)GetProcAddress(hMod, "ShareAPIs");
		pfnGetCurModule_t fnMod = (pfnGetCurModule_t)GetProcAddress(hMod, "IFM_GetCurModule");
		CHECK_COND(fnShare != 0 && fnMod != 0, "ShareAPIs and IFM_GetCurModule exported");
		if (fnShare && fnMod) {
			CHECK_COND(fnMod() == kBackends[i].expectedModule, "IFM_GetCurModule matches expected qioModule_e");
			testIFaceMgr_c mgr;
			fnShare(&mgr);
			CHECK_COND(mgr.lastProvider != 0, "RendererBackendAPI0001 provider registered");
			if (mgr.lastProvider) {
				rbAPI_i *backendAPI = (rbAPI_i *)(void *)mgr.lastProvider;
				CHECK_COND(backendAPI->getType() == kBackends[i].expectedType, "rbAPI_i::getType matches expected backEndType_e");
			}
		}
		FreeLibrary(hMod);
	}
	puts("PASS all 7 production backend DLLs load, export distinct qioModule_e IDs, and register matching rbAPI_i instances");
}

static void TestSharedBackendUtilities() {
	// 1. Verify rVert_c 8-float constructor initializes vertex color to opaque white (fixes sky dome vertex color)
	rVert_c skyV(0.f, 1.f, 0.f, 1.f, 2.f, 3.f, 0.25f, 0.75f);
	CHECK_COND(skyV.color[0] == 255 && skyV.color[1] == 255 && skyV.color[2] == 255 && skyV.color[3] == 255,
		"rVert_c(8 floats) initializes RGBA to 255");

	// 2. Verify clip-space conversion across OpenGL, D3D9, D3D10/11/Metal, and Vulkan
	matrix_c glProj;
	glProj.setupProjection(90.f, 90.f, 1.f, 1000.f);
	matrix_c d3dProj, vkProj;
	RB_ConvertProjectionMatrix(glProj, d3dProj, RB_CLIP_D3D10_11_METAL, 640, 480);
	RB_ConvertProjectionMatrix(glProj, vkProj, RB_CLIP_VULKAN, 640, 480);

	// Near plane point (0, 0, -1, 1) in eye space must map to z_clip = 0 in [0, 1] clip space
	float nearClipZ = d3dProj[2] * 0.f + d3dProj[6] * 0.f + d3dProj[10] * (-1.f) + d3dProj[14] * 1.f;
	CHECK_COND(fabs(nearClipZ) < 1e-4f, "D3D10/11/Metal near plane maps to z = 0");
	// Vulkan Y column must be negated relative to D3D10/11/Metal
	CHECK_COND(fabs(vkProj[5] + d3dProj[5]) < 1e-5f, "Vulkan clip-space Y axis negated relative to D3D10/11/Metal");

	// 3. Verify mirror/portal-depth cull reversal (odd portalDepth flips winding, even portalDepth restores it)
	rbSharedState_c st;
	st.initDefaults(RB_CLIP_D3D10_11_METAL, 640, 480);
	CHECK_COND(st.resolveCullType(CT_FRONT_SIDED, false) == CT_FRONT_SIDED, "Normal front cull (portalDepth=0)");
	st.setIsMirror(true);
	st.portalDepth = 1;
	CHECK_COND(st.resolveCullType(CT_FRONT_SIDED, false) == CT_BACK_SIDED, "Odd mirror portalDepth=1 reverses front->back cull");
	CHECK_COND(st.resolveCullType(CT_TWO_SIDED, false) == CT_TWO_SIDED, "Mirror preserves two-sided cull");
	st.portalDepth = 2;
	CHECK_COND(st.resolveCullType(CT_FRONT_SIDED, false) == CT_FRONT_SIDED, "Double mirror portalDepth=2 restores front cull");

	// 4. Verify mipmap chain & screenshot utilities
	byte src4x4[4 * 4 * 4];
	for (u32 i = 0; i < 16; i++) {
		src4x4[i * 4 + 0] = 200;
		src4x4[i * 4 + 1] = 100;
		src4x4[i * 4 + 2] = 50;
		src4x4[i * 4 + 3] = 255;
	}
	arraySTD_c<byte> mipBytes;
	arraySTD_c<rbMipLevel_s> mipLevels;
	RB_BuildMipChainRGBA(src4x4, 4, 4, mipBytes, mipLevels, true);
	CHECK_COND(mipLevels.size() == 3, "4x4 mipmap chain produces 3 levels (4x4, 2x2, 1x1)");
	CHECK_COND(mipBytes[0] == 50 && mipBytes[1] == 100 && mipBytes[2] == 200 && mipBytes[3] == 255, "BGRA swizzle in RB_BuildMipChainRGBA");

	byte *rgbBottomUp = RB_AllocBottomUpRGBFromTopDown32(mipBytes.getArray(), 4 * 4, 4, 4, true);
	CHECK_COND(rgbBottomUp != 0 && rgbBottomUp[0] == 200 && rgbBottomUp[1] == 100 && rgbBottomUp[2] == 50, "Bottom-up RGB conversion from BGRA");
	delete[] rgbBottomUp;

	// 5. Verify procedural meshes
	rVertexBuffer_c pVB;
	rIndexBuffer_c pIB;
	const float halfSizes[3] = { 16.f, 16.f, 16.f };
	RB_BuildBoxMesh(halfSizes, pVB, pIB);
	CHECK_COND(pVB.size() > 0 && pIB.getNumIndices() == 36, "RB_BuildBoxMesh builds 12 triangles (36 indices)");
	RB_BuildSphereMesh(vec3_c(0, 0, 0), 32.f, 8, 8, pVB, pIB);
	CHECK_COND(pVB.size() > 0 && pIB.getNumIndices() > 0, "RB_BuildSphereMesh produces non-empty geometry");

	puts("PASS DRY backEndShared state, clip-space, image/mipmap, and procedural mesh unit tests");
}

static void TestUnifiedHLSLCompilationAllProfiles() {
	struct profilePair_s {
		int apiVer;
		const char *vsProf;
		const char *psProf;
		const char *label;
	};
	static const profilePair_s kProfiles[] = {
		{ 9,  "vs_3_0", "ps_3_0", "DX9 SM 3.0"  },
		{ 10, "vs_4_0", "ps_4_0", "DX10 SM 4.0" },
		{ 11, "vs_5_0", "ps_5_0", "DX11 SM 5.0" }
	};

	u32 compiledCount = 0;
	for (u32 p = 0; p < 3; p++) {
		for (int st = 0; st < RB_NUM_SHADER_TYPES; st++) {
			rbShaderPermutation_s perm;
			perm.shaderType = (rbShaderType_e)st;
			if (st == RB_SHADER_GENERIC) {
				perm.flags = RBPF_HAS_LIGHTMAP | RBPF_HAS_VERTEX_COLORS | RBPF_HAS_MATERIAL_COLOR |
					RBPF_HAS_ALPHAFUNC | RBPF_HAS_SUNLIGHT | RBPF_HAS_DIR_SHADOW_MAP | RBPF_ENABLE_SHADOW_BLUR;
			} else if (st == RB_SHADER_PER_PIXEL_LIGHTING) {
				perm.flags = RBPF_HAS_BUMP_MAP | RBPF_HAS_SPECULAR_MAP | RBPF_SPOT_SHADOW_MAP | RBPF_HAS_LIGHT_COLOR;
			} else if (st == RB_SHADER_2D) {
				perm.postProcessMode = RBPOST_BLOOM;
			}

			arraySTD_c<byte> vsCode, psCode;
			bool vsErr = RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "VSMain", kProfiles[p].vsProf, kProfiles[p].apiVer, vsCode);
			bool psErr = RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "PSMain", kProfiles[p].psProf, kProfiles[p].apiVer, psCode);
			CHECK_COND(!vsErr && vsCode.size() > 0, kProfiles[p].label);
			CHECK_COND(!psErr && psCode.size() > 0, kProfiles[p].label);
			if (!vsErr && !psErr) {
				compiledCount += 2;
			}
		}
	}
	RB_ShutdownD3DCompiler();
	CHECK_COND(compiledCount == 42, "All 42 unified HLSL VS/PS shaders compiled across SM 3.0, SM 4.0, and SM 5.0");
	puts("PASS 42/42 unified HLSL shader compilations across DX9 (SM 3.0), DX10 (SM 4.0), and DX11 (SM 5.0)");
}

static void TestVulkanSPIRVAndDriverAcceptance() {
	static const char *kSpvFiles[14] = {
		"spirv/genericShader.vert.spv",    "spirv/genericShader.frag.spv",
		"spirv/perPixelLighting.vert.spv", "spirv/perPixelLighting.frag.spv",
		"spirv/cubeMapShader.vert.spv",    "spirv/cubeMapShader.frag.spv",
		"spirv/blendMap.vert.spv",         "spirv/blendMap.frag.spv",
		"spirv/shader2D.vert.spv",         "spirv/shader2D.frag.spv",
		"spirv/depthPass.vert.spv",        "spirv/depthPass.frag.spv",
		"spirv/showNormalColors.vert.spv", "spirv/showNormalColors.frag.spv"
	};

	VkInstance inst = 0;
	VkDevice dev = 0;
	bool hasLiveVkDevice = false;
	if (!VK_LoadLibrary()) {
		VkApplicationInfo app;
		memset(&app, 0, sizeof(app));
		app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
		app.pApplicationName = "QioRendererBackendsTest";
		app.apiVersion = VK_API_VERSION_1_0;

		static const char *instExts[] = { "VK_KHR_surface", "VK_KHR_win32_surface" };
		VkInstanceCreateInfo ici;
		memset(&ici, 0, sizeof(ici));
		ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
		ici.pApplicationInfo = &app;
		ici.enabledExtensionCount = 2;
		ici.ppEnabledExtensionNames = instExts;
		if (vkd.CreateInstance(&ici, 0, &inst) == VK_SUCCESS && inst != 0 && !VK_LoadInstanceFunctions(inst)) {
			u32 gpuCount = 0;
			if (vkd.EnumeratePhysicalDevices(inst, &gpuCount, 0) == VK_SUCCESS && gpuCount > 0) {
				arraySTD_c<VkPhysicalDevice> gpus;
				gpus.resize(gpuCount);
				vkd.EnumeratePhysicalDevices(inst, &gpuCount, gpus.getArray());

				float prio = 1.0f;
				VkDeviceQueueCreateInfo qci;
				memset(&qci, 0, sizeof(qci));
				qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
				qci.queueFamilyIndex = 0;
				qci.queueCount = 1;
				qci.pQueuePriorities = &prio;

				static const char *devExts[] = { "VK_KHR_swapchain" };
				VkDeviceCreateInfo dci;
				memset(&dci, 0, sizeof(dci));
				dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
				dci.queueCreateInfoCount = 1;
				dci.pQueueCreateInfos = &qci;
				dci.enabledExtensionCount = 1;
				dci.ppEnabledExtensionNames = devExts;

				if (vkd.CreateDevice(gpus[0], &dci, 0, &dev) == VK_SUCCESS && dev != 0 && !VK_LoadDeviceFunctions(dev)) {
					hasLiveVkDevice = true;
				}
			}
		}
	}
	CHECK_COND(hasLiveVkDevice, "Live Vulkan VkDevice initialized for SPIR-V driver validation");

	u32 driverAccepted = 0;
	for (u32 i = 0; i < 14; i++) {
		void *raw = 0;
		long len = g_vfs->FS_ReadFile(kSpvFiles[i], &raw);
		CHECK_COND(len >= 20 && (len % 4) == 0 && raw != 0, kSpvFiles[i]);
		if (len >= 20 && (len % 4) == 0 && raw != 0) {
			const u32 *words = (const u32 *)raw;
			CHECK_COND(words[0] == 0x07230203u, "SPIR-V magic 0x07230203");
			CHECK_COND(words[1] == 0x00010000u, "SPIR-V 1.0 version header");

			if (hasLiveVkDevice) {
				VkShaderModuleCreateInfo smci;
				memset(&smci, 0, sizeof(smci));
				smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
				smci.codeSize = (size_t)len;
				smci.pCode = words;
				VkShaderModule mod = VK_NULL_HANDLE;
				VkResult vr = vkd.CreateShaderModule(dev, &smci, 0, &mod);
				CHECK_COND(vr == VK_SUCCESS && mod != VK_NULL_HANDLE, kSpvFiles[i]);
				if (vr == VK_SUCCESS && mod != VK_NULL_HANDLE) {
					driverAccepted++;
					vkd.DestroyShaderModule(dev, mod, 0);
				}
			}
		}
		if (raw) g_vfs->FS_FreeFile(raw);
	}

	if (dev && vkd.DestroyDevice) vkd.DestroyDevice(dev, 0);
	if (inst && vkd.DestroyInstance) vkd.DestroyInstance(inst, 0);
	VK_UnloadLibrary();

	CHECK_COND(driverAccepted == 14, "All 14 SPIR-V modules accepted by live Vulkan ICD vkCreateShaderModule");
	puts("PASS 14/14 Vulkan SPIR-V binaries validated and accepted by live Vulkan hardware driver");
}

static void TestMetalMSLShaders() {
	for (int i = 0; i < RB_NUM_SHADER_TYPES; i++) {
		str combinedMSL;
		str err;
		bool failed = MTL_LoadAndValidateMSLShader(g_vfs, g_core, (rbShaderType_e)i, combinedMSL, err);
		CHECK_COND(!failed && combinedMSL.length() > 256, MTL_GetShaderMSLFileName((rbShaderType_e)i));
	}

	// Negative tests: ensure validator catches HLSL leakage and unbalanced braces
	str negErr;
	const char *badHLSL =
		"#include <metal_stdlib>\nusing namespace metal;\n"
		"struct QioUniforms { float4 u_mvpCol0; uint4 u_permFlags; };\n"
		"cbuffer Bad { float4 x; };\n"
		"vertex float4 VSMain(int a [[stage_in]], constant QioUniforms &u [[buffer(1)]]) [[position]] { return u.u_mvpCol0; }\n"
		"fragment float4 FSMain(int a [[stage_in]], constant QioUniforms &u [[buffer(1)]]) { return u.u_mvpCol0; }\n";
	CHECK_COND(MTL_ValidateMSLSourceText(badHLSL, "badHLSL.metal", negErr) == true, "Rejects illegal HLSL cbuffer token");

	const char *badBraces =
		"#include <metal_stdlib>\nusing namespace metal;\n"
		"struct QioUniforms { float4 u_mvpCol0; uint4 u_permFlags; };\n"
		"vertex float4 VSMain(int a [[stage_in]], constant QioUniforms &u [[buffer(1)]]) [[position]] { return u.u_mvpCol0;\n"
		"fragment float4 FSMain(int a [[stage_in]], constant QioUniforms &u [[buffer(1)]]) { return u.u_mvpCol0; }\n";
	CHECK_COND(MTL_ValidateMSLSourceText(badBraces, "badBraces.metal", negErr) == true, "Rejects unbalanced braces");

	puts("PASS 7/7 Apple Metal (.metal) shader translation units validated (+ negative rejection checks)");
}

int main(int argc, char **argv) {
	setvbuf(stdout, 0, _IONBF, 0);
	if (argc >= 2 && argv[1][0]) {
		strncpy(g_baseQioDir, argv[1], sizeof(g_baseQioDir) - 1);
	}
	if (argc >= 3 && argv[2][0]) {
		strncpy(g_systemDir, argv[2], sizeof(g_systemDir) - 1);
	}

	static vfsAPI_s s_testVFS;
	memset(&s_testVFS, 0, sizeof(s_testVFS));
	s_testVFS.FS_ReadFile = TestVFS_ReadFile;
	s_testVFS.FS_FreeFile = TestVFS_FreeFile;
	g_vfs = &s_testVFS;

	static coreAPI_s s_testCore;
	memset(&s_testCore, 0, sizeof(s_testCore));
	s_testCore.Print = TestCore_Print;
	s_testCore.RedWarning = TestCore_RedWarning;
	g_core = &s_testCore;

	TestUniformLayout();
	TestAllSevenBackendDLLs();
	TestSharedBackendUtilities();
	TestUnifiedHLSLCompilationAllProfiles();
	TestVulkanSPIRVAndDriverAcceptance();
	TestMetalMSLShaders();

	if (g_failures != 0) {
		printf("FAILED: %d regression check(s) failed.\n", g_failures);
		return 1;
	}
	puts("ALL RENDERER BACKEND UNIT & SHADER REGRESSION CHECKS PASSED.");
	return 0;
}
