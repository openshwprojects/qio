/*
============================================================================
Copyright (C) 2012-2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx9_shader.cpp - SM 3.0 HLSL shader compilation & caching via D3DCompiler_47.dll
#include "dx9_shader.h"
#include "../backEndShared/rbD3DCompiler.h"

static arraySTD_c<dx9Shader_c *> g_dx9Shaders;

dx9Shader_c *DX9_RegisterShader(const rbShaderPermutation_s &perm) {
	if (pDev == 0) {
		return 0;
	}
	for (u32 i = 0; i < g_dx9Shaders.size(); i++) {
		dx9Shader_c *s = g_dx9Shaders[i];
		if (s->perm.equals(perm)) {
			return s->isValid() ? s : 0;
		}
	}

	dx9Shader_c *entry = new dx9Shader_c();
	entry->perm = perm;
	g_dx9Shaders.push_back(entry);

	arraySTD_c<byte> vsCode;
	arraySTD_c<byte> psCode;
	if (RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "VSMain", "vs_3_0", 9, vsCode)) {
		return 0;
	}
	if (RB_CompileUnifiedHLSL(g_vfs, g_core, perm.shaderType, perm, "PSMain", "ps_3_0", 9, psCode)) {
		return 0;
	}

	HRESULT hr = pDev->CreateVertexShader((const DWORD *)vsCode.getArray(), &entry->vs);
	if (FAILED(hr) || entry->vs == 0) {
		if (g_core) g_core->RedWarning("DX9_RegisterShader: CreateVertexShader failed (0x%08x)\n", (unsigned int)hr);
		return 0;
	}
	hr = pDev->CreatePixelShader((const DWORD *)psCode.getArray(), &entry->ps);
	if (FAILED(hr) || entry->ps == 0) {
		if (g_core) g_core->RedWarning("DX9_RegisterShader: CreatePixelShader failed (0x%08x)\n", (unsigned int)hr);
		entry->vs->Release();
		entry->vs = 0;
		return 0;
	}
	return entry;
}

void DX9_ShutdownHLSLShaders() {
	for (u32 i = 0; i < g_dx9Shaders.size(); i++) {
		delete g_dx9Shaders[i];
	}
	g_dx9Shaders.clear();
	RB_ShutdownD3DCompiler();
}
