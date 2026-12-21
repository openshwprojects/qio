/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx11_shader.cpp - DirectX 11 SM 5.0 / 4.0 HLSL compilation & caching via rbD3DCompiler
#include "dx11_shader.h"
#include "../backEndShared/rbD3DCompiler.h"

static arraySTD_c<dx11Shader_c *> g_dx11Shaders;

dx11Shader_c *DX11_RegisterShader(const rbShaderPermutation_s &perm) {
	for (u32 i = 0; i < g_dx11Shaders.size(); i++) {
		dx11Shader_c *s = g_dx11Shaders[i];
		if (s->perm.equals(perm)) {
			return s;
		}
	}
	if (g_d3d11Dev == 0) {
		return 0;
	}

	const char *vsProfile = (g_d3d11FeatureLevel >= D3D_FEATURE_LEVEL_11_0) ? "vs_5_0" : "vs_4_0";
	const char *psProfile = (g_d3d11FeatureLevel >= D3D_FEATURE_LEVEL_11_0) ? "ps_5_0" : "ps_4_0";

	arraySTD_c<byte> vsBytes;
	arraySTD_c<byte> psBytes;
	bool vsErr = RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "VSMain", vsProfile, 11, vsBytes);
	bool psErr = RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "PSMain", psProfile, 11, psBytes);

	dx11Shader_c *ret = new dx11Shader_c();
	ret->perm = perm;

	if (!vsErr && !psErr && vsBytes.size() > 0 && psBytes.size() > 0) {
		HRESULT hrVS = g_d3d11Dev->CreateVertexShader(vsBytes.getArray(), vsBytes.size(), 0, &ret->vs);
		HRESULT hrPS = g_d3d11Dev->CreatePixelShader(psBytes.getArray(), psBytes.size(), 0, &ret->ps);
		if (FAILED(hrVS) || FAILED(hrPS)) {
			if (g_core) {
				g_core->RedWarning("DX11_RegisterShader: CreateVertexShader/CreatePixelShader failed (0x%08x / 0x%08x)\n",
					(unsigned int)hrVS, (unsigned int)hrPS);
			}
			ret->destroy();
		} else if (perm.shaderType == RB_SHADER_2D) {
			HRESULT hrIL = g_d3d11Dev->CreateInputLayout(
				g_dx11Vert2DLayout, g_dx11Vert2DLayoutCount,
				vsBytes.getArray(), vsBytes.size(), &ret->layout2D);
			if (FAILED(hrIL)) {
				if (g_core) g_core->RedWarning("DX11_RegisterShader: CreateInputLayout(2D) failed (0x%08x)\n", (unsigned int)hrIL);
				ret->destroy();
			}
		} else {
			HRESULT hrIL = g_d3d11Dev->CreateInputLayout(
				g_dx11Vert3DLayout, g_dx11Vert3DLayoutCount,
				vsBytes.getArray(), vsBytes.size(), &ret->layout3D);
			if (FAILED(hrIL)) {
				if (g_core) g_core->RedWarning("DX11_RegisterShader: CreateInputLayout(3D) failed (0x%08x)\n", (unsigned int)hrIL);
				ret->destroy();
			} else if (perm.shaderType == RB_SHADER_DEPTH_PASS) {
				g_d3d11Dev->CreateInputLayout(
					g_dx11VertShadowLayout, g_dx11VertShadowLayoutCount,
					vsBytes.getArray(), vsBytes.size(), &ret->layoutShadow);
			}
		}
	}

	g_dx11Shaders.push_back(ret);
	return ret;
}

void DX11_ShutdownHLSLShaders() {
	for (u32 i = 0; i < g_dx11Shaders.size(); i++) {
		delete g_dx11Shaders[i];
	}
	g_dx11Shaders.clear();
	RB_ShutdownD3DCompiler();
}
