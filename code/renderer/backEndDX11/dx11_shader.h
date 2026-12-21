/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx11_shader.h - DirectX 11 SM 5.0 / 4.0 HLSL shader permutation cache
#ifndef __DX11_SHADER_H__
#define __DX11_SHADER_H__

#include "dx11_local.h"
#include "../backEndShared/rbUniformData.h"

class dx11Shader_c {
public:
	rbShaderPermutation_s perm;
	ID3D11VertexShader *vs;
	ID3D11PixelShader *ps;
	ID3D11InputLayout *layout3D;
	ID3D11InputLayout *layout2D;
	ID3D11InputLayout *layoutShadow;

	dx11Shader_c() : vs(0), ps(0), layout3D(0), layout2D(0), layoutShadow(0) {}
	~dx11Shader_c() {
		destroy();
	}
	void destroy() {
		if (layoutShadow) {
			layoutShadow->Release();
			layoutShadow = 0;
		}
		if (layout2D) {
			layout2D->Release();
			layout2D = 0;
		}
		if (layout3D) {
			layout3D->Release();
			layout3D = 0;
		}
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
		return vs != 0 && ps != 0 && (layout3D != 0 || layout2D != 0);
	}
};

dx11Shader_c *DX11_RegisterShader(const rbShaderPermutation_s &perm);
void DX11_ShutdownHLSLShaders();

#endif // __DX11_SHADER_H__
