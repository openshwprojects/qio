/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx10_shader.cpp - DirectX 10 SM 4.0 HLSL compilation & caching via rbD3DCompiler
#include "dx10_shader.h"
#include "../backEndShared/rbD3DCompiler.h"

static arraySTD_c<dx10Shader_c *> g_dx10Shaders;

dx10Shader_c *DX10_RegisterShader(const rbShaderPermutation_s &perm) {
	for (u32 i = 0; i < g_dx10Shaders.size(); i++) {
		dx10Shader_c *s = g_dx10Shaders[i];
		if (s->perm.equals(perm)) {
			return s;
		}
	}
	if (g_d3d10Dev == 0) {
		return 0;
	}

	arraySTD_c<byte> vsBytes;
	arraySTD_c<byte> psBytes;
	bool vsErr = RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "VSMain", "vs_4_0", 10, vsBytes);
	bool psErr = RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "PSMain", "ps_4_0", 10, psBytes);

	dx10Shader_c *ret = new dx10Shader_c();
	ret->perm = perm;

	if (!vsErr && !psErr && vsBytes.size() > 0 && psBytes.size() > 0) {
		HRESULT hrVS = g_d3d10Dev->CreateVertexShader(vsBytes.getArray(), vsBytes.size(), &ret->vs);
		HRESULT hrPS = g_d3d10Dev->CreatePixelShader(psBytes.getArray(), psBytes.size(), &ret->ps);
		if (FAILED(hrVS) || FAILED(hrPS)) {
			if (g_core) {
				g_core->RedWarning("DX10_RegisterShader: CreateVertexShader/CreatePixelShader failed (0x%08x / 0x%08x)\n",
					(unsigned int)hrVS, (unsigned int)hrPS);
			}
			ret->destroy();
		} else if (perm.shaderType == RB_SHADER_2D) {
			HRESULT hrIL = g_d3d10Dev->CreateInputLayout(
				g_dx10Vert2DLayout, g_dx10Vert2DLayoutCount,
				vsBytes.getArray(), vsBytes.size(), &ret->layout2D);
			if (FAILED(hrIL)) {
				if (g_core) g_core->RedWarning("DX10_RegisterShader: CreateInputLayout(2D) failed (0x%08x)\n", (unsigned int)hrIL);
				ret->destroy();
			}
		} else {
			HRESULT hrIL = g_d3d10Dev->CreateInputLayout(
				g_dx10Vert3DLayout, g_dx10Vert3DLayoutCount,
				vsBytes.getArray(), vsBytes.size(), &ret->layout3D);
			if (FAILED(hrIL)) {
				if (g_core) g_core->RedWarning("DX10_RegisterShader: CreateInputLayout(3D) failed (0x%08x)\n", (unsigned int)hrIL);
				ret->destroy();
			} else if (perm.shaderType == RB_SHADER_DEPTH_PASS) {
				g_d3d10Dev->CreateInputLayout(
					g_dx10VertShadowLayout, g_dx10VertShadowLayoutCount,
					vsBytes.getArray(), vsBytes.size(), &ret->layoutShadow);
			}
		}
	}

	g_dx10Shaders.push_back(ret);
	return ret;
}

void DX10_ShutdownHLSLShaders() {
	for (u32 i = 0; i < g_dx10Shaders.size(); i++) {
		delete g_dx10Shaders[i];
	}
	g_dx10Shaders.clear();
	RB_ShutdownD3DCompiler();
}
