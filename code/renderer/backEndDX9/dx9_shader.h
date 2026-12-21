/*
============================================================================
Copyright (C) 2012-2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx9_shader.h - SM 3.0 HLSL shader cache for DirectX 9 backend
#ifndef __DX9_SHADER_H__
#define __DX9_SHADER_H__

#include "dx9_local.h"
#include "../backEndShared/rbUniformData.h"

class dx9Shader_c {
public:
	rbShaderPermutation_s perm;
	IDirect3DVertexShader9 *vs;
	IDirect3DPixelShader9 *ps;

	dx9Shader_c() : vs(0), ps(0) {}
	~dx9Shader_c() {
		if (vs) {
			vs->Release();
			vs = 0;
		}
		if (ps) {
			ps->Release();
			ps = 0;
		}
	}
	bool isValid() const {
		return vs != 0 && ps != 0;
	}
};

dx9Shader_c *DX9_RegisterShader(const rbShaderPermutation_s &perm);
void DX9_ShutdownHLSLShaders();

#endif // __DX9_SHADER_H__
