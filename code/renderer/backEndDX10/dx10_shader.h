/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx10_shader.h - DirectX 10 SM 4.0 HLSL shader permutation cache
#ifndef __DX10_SHADER_H__
#define __DX10_SHADER_H__

#include "dx10_local.h"
#include "../backEndShared/rbUniformData.h"

class dx10Shader_c {
public:
	rbShaderPermutation_s perm;
	ID3D10VertexShader *vs;
	ID3D10PixelShader *ps;
	ID3D10InputLayout *layout3D;
	ID3D10InputLayout *layout2D;
	ID3D10InputLayout *layoutShadow;

	dx10Shader_c() : vs(0), ps(0), layout3D(0), layout2D(0), layoutShadow(0) {}
	~dx10Shader_c() {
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

dx10Shader_c *DX10_RegisterShader(const rbShaderPermutation_s &perm);
void DX10_ShutdownHLSLShaders();

#endif // __DX10_SHADER_H__
