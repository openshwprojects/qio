/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbD3DCompiler.cpp - dynamic D3DCompiler_47.dll HLSL compilation helper for DX9, DX10, and DX11
#include "rbD3DCompiler.h"
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <shared/str.h>
#include <materialSystem/mat_public.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <unknwn.h>
#include <stdio.h>
#include <direct.h>

#ifdef _MSC_VER
typedef unsigned __int64 qioHash64_t;
#define QIO_FNV64_OFFSET 14695981039346656037ui64
#define QIO_FNV64_SEED2  11400714819323198485ui64
#define QIO_FNV64_PRIME  1099511628211ui64
#else
typedef unsigned long long qioHash64_t;
#define QIO_FNV64_OFFSET 14695981039346656037ULL
#define QIO_FNV64_SEED2  11400714819323198485ULL
#define QIO_FNV64_PRIME  1099511628211ULL
#endif

struct rbCachedHlslFile_s {
	str path;
	arraySTD_c<byte> data;
};

static arraySTD_c<rbCachedHlslFile_s *> g_hlslVfsCache;
static bool g_bShaderCacheDirReady = false;

static const arraySTD_c<byte> *RB_GetCachedHlslFile(vfsAPI_s *vfs, const char *vfsPath) {
	if (vfs == 0 || vfsPath == 0 || vfsPath[0] == 0) {
		return 0;
	}
	for (u32 i = 0; i < g_hlslVfsCache.size(); i++) {
		if (g_hlslVfsCache[i] && !_stricmp(g_hlslVfsCache[i]->path.c_str(), vfsPath)) {
			return &g_hlslVfsCache[i]->data;
		}
	}
	char *buf = 0;
	int len = vfs->FS_ReadFile(vfsPath, (void **)&buf);
	if (buf == 0 || len <= 0) {
		if (buf) {
			vfs->FS_FreeFile(buf);
		}
		return 0;
	}
	rbCachedHlslFile_s *entry = new rbCachedHlslFile_s();
	entry->path = vfsPath;
	entry->data.resize((u32)len);
	memcpy(entry->data.getArray(), buf, (size_t)len);
	vfs->FS_FreeFile(buf);
	g_hlslVfsCache.push_back(entry);
	return &entry->data;
}

static qioHash64_t RB_HashBytes64(qioHash64_t h, const void *data, size_t len) {
	const unsigned char *p = (const unsigned char *)data;
	for (size_t i = 0; i < len; i++) {
		h ^= (qioHash64_t)p[i];
		h *= QIO_FNV64_PRIME;
	}
	return h;
}

static void RB_BuildShaderCachePath(
	const char *fullSource,
	size_t fullSourceLen,
	const arraySTD_c<byte> *commonBytes,
	const char *entryPoint,
	const char *targetProfile,
	UINT compileFlags,
	char *outPath,
	size_t outPathCap)
{
	static const char tag[] = "QIO_DXBC_CACHE_V1\n";
	qioHash64_t h1 = QIO_FNV64_OFFSET;
	qioHash64_t h2 = QIO_FNV64_SEED2;

	h1 = RB_HashBytes64(h1, tag, sizeof(tag) - 1);
	h2 = RB_HashBytes64(h2, tag, sizeof(tag) - 1);
	h1 = RB_HashBytes64(h1, targetProfile, strlen(targetProfile) + 1);
	h2 = RB_HashBytes64(h2, entryPoint, strlen(entryPoint) + 1);
	h1 = RB_HashBytes64(h1, entryPoint, strlen(entryPoint) + 1);
	h2 = RB_HashBytes64(h2, targetProfile, strlen(targetProfile) + 1);
	h1 = RB_HashBytes64(h1, &compileFlags, sizeof(compileFlags));
	h2 = RB_HashBytes64(h2, &compileFlags, sizeof(compileFlags));
	h1 = RB_HashBytes64(h1, fullSource, fullSourceLen);
	h2 = RB_HashBytes64(h2, fullSource, fullSourceLen);
	if (commonBytes && commonBytes->size() > 0) {
		h1 = RB_HashBytes64(h1, commonBytes->getArray(), commonBytes->size());
		h2 = RB_HashBytes64(h2, commonBytes->getArray(), commonBytes->size());
	}

	_snprintf(outPath, outPathCap, "shadercache/hlsl_%08x%08x%08x%08x.dxbc",
		(unsigned int)(h1 >> 32), (unsigned int)(h1 & 0xffffffffu),
		(unsigned int)(h2 >> 32), (unsigned int)(h2 & 0xffffffffu));
	outPath[outPathCap - 1] = 0;
}

static bool RB_TryLoadCachedDXBC(const char *cachePath, arraySTD_c<byte> &outBytecode) {
	FILE *fp = fopen(cachePath, "rb");
	if (fp == 0) {
		return false;
	}
	u32 header[2] = { 0, 0 };
	if (fread(header, sizeof(u32), 2, fp) != 2 || header[0] != 0x42584451u || header[1] == 0 || header[1] > 16u * 1024u * 1024u) {
		fclose(fp);
		return false;
	}
	outBytecode.resize(header[1]);
	size_t nRead = fread(outBytecode.getArray(), 1, header[1], fp);
	fclose(fp);
	if (nRead != header[1]) {
		outBytecode.clear();
		return false;
	}
	return true;
}

static void RB_SaveCachedDXBC(const char *cachePath, const void *bytes, u32 byteLen) {
	if (bytes == 0 || byteLen == 0) {
		return;
	}
	if (!g_bShaderCacheDirReady) {
		_mkdir("shadercache");
		g_bShaderCacheDirReady = true;
	}
	char tmpPath[256];
	_snprintf(tmpPath, sizeof(tmpPath), "%s.%u.tmp", cachePath, (unsigned int)GetCurrentProcessId());
	tmpPath[sizeof(tmpPath) - 1] = 0;
	FILE *fp = fopen(tmpPath, "wb");
	if (fp == 0) {
		return;
	}
	u32 header[2] = { 0x42584451u, byteLen };
	bool ok = (fwrite(header, sizeof(u32), 2, fp) == 2) &&
		(fwrite(bytes, 1, byteLen, fp) == byteLen);
	fclose(fp);
	if (ok) {
		if (!MoveFileExA(tmpPath, cachePath, MOVEFILE_REPLACE_EXISTING)) {
			remove(tmpPath);
		}
	} else {
		remove(tmpPath);
	}
}

struct qioD3DShaderMacro_s {
	const char *Name;
	const char *Definition;
};

struct iqioD3DBlob_i : public IUnknown {
	virtual LPVOID STDMETHODCALLTYPE GetBufferPointer() = 0;
	virtual SIZE_T STDMETHODCALLTYPE GetBufferSize() = 0;
};

enum qioD3DIncludeType_e {
	QIO_D3D_INCLUDE_LOCAL = 0,
	QIO_D3D_INCLUDE_SYSTEM = 1,
	QIO_D3D_INCLUDE_FORCE_DWORD = 0x7fffffff
};

// Note: ID3DInclude is NOT derived from IUnknown in Microsoft's d3dcommon.h!
struct iqioD3DInclude_i {
	virtual HRESULT STDMETHODCALLTYPE Open(qioD3DIncludeType_e IncludeType, LPCSTR pFileName, LPCVOID pParentData, LPCVOID *ppData, UINT *pBytes) = 0;
	virtual HRESULT STDMETHODCALLTYPE Close(LPCVOID pData) = 0;
};

class rbVfsD3DInclude_c : public iqioD3DInclude_i {
	vfsAPI_s *vfs;
public:
	rbVfsD3DInclude_c(vfsAPI_s *inVfs) : vfs(inVfs) {}
	virtual HRESULT STDMETHODCALLTYPE Open(qioD3DIncludeType_e IncludeType, LPCSTR pFileName, LPCVOID pParentData, LPCVOID *ppData, UINT *pBytes) {
		if (vfs == 0 || pFileName == 0 || ppData == 0 || pBytes == 0) {
			return E_FAIL;
		}
		str path = "hlsl/unified/";
		path.append(pFileName);
		const arraySTD_c<byte> *cached = RB_GetCachedHlslFile(vfs, path.c_str());
		if (cached == 0 || cached->size() == 0) {
			return E_FAIL;
		}
		byte *copy = new byte[cached->size()];
		memcpy(copy, cached->getArray(), cached->size());
		*ppData = copy;
		*pBytes = (UINT)cached->size();
		return S_OK;
	}
	virtual HRESULT STDMETHODCALLTYPE Close(LPCVOID pData) {
		if (pData) {
			delete[] (const byte *)pData;
		}
		return S_OK;
	}
};

typedef HRESULT (WINAPI *pfnD3DCompile_t)(
	LPCVOID pSrcData,
	SIZE_T SrcDataSize,
	LPCSTR pSourceName,
	const qioD3DShaderMacro_s *pDefines,
	iqioD3DInclude_i *pInclude,
	LPCSTR pEntrypoint,
	LPCSTR pTarget,
	UINT Flags1,
	UINT Flags2,
	iqioD3DBlob_i **ppCode,
	iqioD3DBlob_i **ppErrorMsgs);

static HMODULE g_hD3DCompilerDLL = 0;
static pfnD3DCompile_t g_pfnD3DCompile = 0;
static bool g_bTriedLoadCompiler = false;

static bool RB_EnsureD3DCompilerLoaded() {
	if (g_pfnD3DCompile) {
		return true;
	}
	if (g_bTriedLoadCompiler) {
		return false;
	}
	g_bTriedLoadCompiler = true;
	static const char *dllNames[] = {
		"D3DCompiler_47.dll",
		"D3DCompiler_46.dll",
		"D3DCompiler_43.dll",
		"D3DCompiler_42.dll"
	};
	for (u32 i = 0; i < sizeof(dllNames) / sizeof(dllNames[0]); i++) {
		g_hD3DCompilerDLL = LoadLibraryA(dllNames[i]);
		if (g_hD3DCompilerDLL) {
			g_pfnD3DCompile = (pfnD3DCompile_t)GetProcAddress(g_hD3DCompilerDLL, "D3DCompile");
			if (g_pfnD3DCompile) {
				return true;
			}
			FreeLibrary(g_hD3DCompilerDLL);
			g_hD3DCompilerDLL = 0;
		}
	}
	return false;
}
#endif // _WIN32

const char *RB_GetUnifiedHLSLFileName(rbShaderType_e shaderType) {
	switch (shaderType) {
		case RB_SHADER_GENERIC:            return "hlsl/unified/genericShader.hlsl";
		case RB_SHADER_PER_PIXEL_LIGHTING: return "hlsl/unified/perPixelLighting.hlsl";
		case RB_SHADER_CUBEMAP:            return "hlsl/unified/cubeMapShader.hlsl";
		case RB_SHADER_BLENDMAP:           return "hlsl/unified/blendMap.hlsl";
		case RB_SHADER_2D:                 return "hlsl/unified/shader2D.hlsl";
		case RB_SHADER_DEPTH_PASS:         return "hlsl/unified/depthPass.hlsl";
		case RB_SHADER_SHOW_NORMALS:       return "hlsl/unified/showNormalColors.hlsl";
		default:                           return "hlsl/unified/genericShader.hlsl";
	}
}

bool RB_D3DCompileAvailable() {
#ifdef _WIN32
	return RB_EnsureD3DCompilerLoaded();
#else
	return false;
#endif
}

void RB_ShutdownD3DCompiler() {
#ifdef _WIN32
	for (u32 i = 0; i < g_hlslVfsCache.size(); i++) {
		delete g_hlslVfsCache[i];
	}
	g_hlslVfsCache.clear();
	if (g_hD3DCompilerDLL) {
		FreeLibrary(g_hD3DCompilerDLL);
		g_hD3DCompilerDLL = 0;
	}
	g_pfnD3DCompile = 0;
	g_bTriedLoadCompiler = false;
#endif
}

static void RB_AppendPermutationDefines(str &header, const rbShaderPermutation_s &perm, int apiLevel) {
	char tmp[128];
	sprintf(tmp, "#define QIO_HLSL_API %d\n", apiLevel);
	header.append(tmp);
	sprintf(tmp, "#define QIO_RELIEF_MODE %d\n", perm.reliefMappingMode);
	header.append(tmp);
	sprintf(tmp, "#define QIO_CUBEMAP_MODE %d\n", perm.cubeMapMode);
	header.append(tmp);
	sprintf(tmp, "#define QIO_POSTPROCESS_MODE %d\n", perm.postProcessMode);
	header.append(tmp);
	sprintf(tmp, "#define AF_NONE %d\n#define AF_GT0 %d\n#define AF_LT128 %d\n#define AF_GE128 %d\n#define AF_D3_ALPHATEST %d\n",
		(int)AF_NONE, (int)AF_GT0, (int)AF_LT128, (int)AF_GE128, (int)AF_D3_ALPHATEST);
	header.append(tmp);

	const u32 f = perm.flags;
	if (f & RBPF_HAS_LIGHTMAP)        header.append("#define HAS_LIGHTMAP 1\n");
	if (f & RBPF_ONLY_LIGHTMAP)       header.append("#define ONLY_USE_LIGHTMAP 1\n");
	if (f & RBPF_HAS_VERTEX_COLORS)   header.append("#define HAS_VERTEXCOLORS 1\n");
	if (f & RBPF_HAS_TEXGEN_ENV)      header.append("#define HAS_TEXGEN_ENVIROMENT 1\n");
	if (f & RBPF_HAS_ALPHAFUNC)       header.append("#define HAS_ALPHAFUNC 1\n");
	if (f & RBPF_HAS_MATERIAL_COLOR)  header.append("#define HAS_MATERIAL_COLOR 1\n");
	if (f & RBPF_HAS_BUMP_MAP)        header.append("#define HAS_BUMP_MAP 1\n");
	if (f & RBPF_HAS_BUMP_HEIGHT_MAP) header.append("#define HAS_BUMP_HEIGHTMAP_MAP 1\n");
	if (f & RBPF_HAS_HEIGHT_MAP)      header.append("#define HAS_HEIGHT_MAP 1\n");
	if (f & RBPF_HAS_DELUXEMAP)       header.append("#define HAS_DELUXEMAP 1\n");
	if (f & RBPF_HAS_SPECULAR_MAP)    header.append("#define HAS_SPECULAR_MAP 1\n");
	if (f & RBPF_HAS_SUNLIGHT)        header.append("#define HAS_SUNLIGHT 1\n");
	if (f & RBPF_HAS_DIR_SHADOW_MAP)  header.append("#define HAS_DIRECTIONAL_SHADOW_MAPPING 1\n");
	if (f & RBPF_HAS_SHADOW_LOD1)     header.append("#define HAS_SHADOWMAP_LOD1 1\n");
	if (f & RBPF_HAS_SHADOW_LOD2)     header.append("#define HAS_SHADOWMAP_LOD2 1\n");
	if (f & RBPF_HAS_MIN_SHADOW)      header.append("#define HAS_MIN_SHADOW 1\n");
	if (f & RBPF_ENABLE_SHADOW_BLUR)  header.append("#define ENABLE_SHADOW_MAPPING_BLUR 1\n");
	if (f & RBPF_IS_SPOTLIGHT)        header.append("#define LIGHT_IS_SPOTLIGHT 1\n");
	if (f & RBPF_SPOT_SHADOW_MAP)     header.append("#define SHADOW_MAPPING_SPOTLIGHT 1\n");
	if (f & RBPF_POINT_SHADOW_MAP)    header.append("#define SHADOW_MAPPING_POINT_LIGHT 1\n");
	if (f & RBPF_IS_TWO_SIDED)        header.append("#define MATERIAL_TWO_SIDED 1\n");
	if (f & RBPF_HAS_LIGHT_COLOR)     header.append("#define HAS_LIGHT_COLOR 1\n");
	if (f & RBPF_HAS_CLIP_PLANE)      header.append("#define HAS_CLIP_PLANE 1\n");
	if (f & RBPF_HAS_BLEND_BOX)       header.append("#define HAS_BLEND_BOX 1\n");
	if (f & RBPF_IGNORE_ANGLE_FACTOR) header.append("#define DEBUG_IGNOREANGLEFACTOR 1\n");
	if (f & RBPF_IGNORE_DIST_FACTOR)  header.append("#define DEBUG_IGNOREDISTANCEFACTOR 1\n");
	if (f & RBPF_SHOW_SPLITS)         header.append("#define DEBUG_SHADOWMAPPING_SHOW_SPLITS 1\n");
	if (f & RBPF_SHOW_SPOT_SHADOWS)   header.append("#define DEBUG_SHOW_SPOTLIGHT_SHADOWS 1\n");
	if (f & RBPF_SHOW_POINT_SHADOWS)  header.append("#define DEBUG_SHOW_POINTLIGHT_SHADOWS 1\n");
	if (perm.reliefMappingMode > 0)   header.append("#define USE_RELIEF_MAPPING 1\n");
}

bool RB_CompileUnifiedHLSL(
	vfsAPI_s *vfs,
	coreAPI_s *core,
	rbShaderType_e shaderType,
	const rbShaderPermutation_s &perm,
	const char *entryPoint,
	const char *targetProfile,
	int apiLevel,
	arraySTD_c<byte> &outBytecode)
{
	outBytecode.clear();
#ifdef _WIN32
	if (vfs == 0) {
		return true;
	}
	const char *fname = RB_GetUnifiedHLSLFileName(shaderType);
	const arraySTD_c<byte> *rawFile = RB_GetCachedHlslFile(vfs, fname);
	if (rawFile == 0 || rawFile->size() == 0) {
		if (core) core->RedWarning("RB_CompileUnifiedHLSL: cannot open %s\n", fname);
		return true;
	}
	const arraySTD_c<byte> *commonFile = RB_GetCachedHlslFile(vfs, "hlsl/unified/qioCommon.hlsl");

	str fullSource;
	RB_AppendPermutationDefines(fullSource, perm, apiLevel);
	fullSource.append((const char *)rawFile->getArray(), (const char *)rawFile->getArray() + rawFile->size());

	// Default balanced optimization level (LEVEL1) compiles 5x-10x faster than LEVEL3 while producing fast GPU code.
	const UINT compileFlags = 0;
	char cachePath[256];
	RB_BuildShaderCachePath(
		fullSource.c_str(),
		(size_t)fullSource.length(),
		commonFile,
		entryPoint,
		targetProfile,
		compileFlags,
		cachePath,
		sizeof(cachePath));

	if (RB_TryLoadCachedDXBC(cachePath, outBytecode)) {
		return false;
	}

	if (!RB_EnsureD3DCompilerLoaded()) {
		if (core) core->RedWarning("RB_CompileUnifiedHLSL: D3DCompiler DLL is not available\n");
		return true;
	}

	rbVfsD3DInclude_c incHandler(vfs);
	iqioD3DBlob_i *codeBlob = 0;
	iqioD3DBlob_i *errBlob = 0;
	HRESULT hr = g_pfnD3DCompile(
		fullSource.c_str(),
		(SIZE_T)fullSource.length(),
		fname,
		0,
		&incHandler,
		entryPoint,
		targetProfile,
		compileFlags,
		0,
		&codeBlob,
		&errBlob);

	if (FAILED(hr) || codeBlob == 0) {
		if (core) {
			const char *errText = (errBlob && errBlob->GetBufferPointer()) ? (const char *)errBlob->GetBufferPointer() : "unknown error";
			core->RedWarning("RB_CompileUnifiedHLSL(%s:%s %s) failed (0x%08x):\n%s\n", fname, entryPoint, targetProfile, (unsigned int)hr, errText);
		}
		if (errBlob) errBlob->Release();
		if (codeBlob) codeBlob->Release();
		return true;
	}
	if (errBlob) {
		errBlob->Release();
	}

	const u32 byteLen = (u32)codeBlob->GetBufferSize();
	outBytecode.resize(byteLen);
	memcpy(outBytecode.getArray(), codeBlob->GetBufferPointer(), byteLen);
	codeBlob->Release();

	RB_SaveCachedDXBC(cachePath, outBytecode.getArray(), byteLen);
	return false;
#else
	return true;
#endif
}
