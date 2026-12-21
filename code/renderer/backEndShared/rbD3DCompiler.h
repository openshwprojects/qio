/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbD3DCompiler.h - dynamic D3DCompiler_47.dll HLSL compilation helper for DX9, DX10, and DX11
#ifndef __RB_D3D_COMPILER_H__
#define __RB_D3D_COMPILER_H__

#include "rbUniformData.h"
#include <shared/typedefs.h>
#include <shared/array.h>

const char *RB_GetUnifiedHLSLFileName(rbShaderType_e shaderType);

bool RB_D3DCompileAvailable();
void RB_ShutdownD3DCompiler();

// Compile a unified HLSL shader from Qio VFS into DXBC / SM3 bytecode.
// apiLevel: 9 (SM 3.0), 10 (SM 4.0), 11 (SM 5.0 / 4.0)
// Returns false on success, true on failure.
bool RB_CompileUnifiedHLSL(
	struct vfsAPI_s *vfs,
	struct coreAPI_s *core,
	rbShaderType_e shaderType,
	const rbShaderPermutation_s &perm,
	const char *entryPoint,
	const char *targetProfile,
	int apiLevel,
	arraySTD_c<byte> &outBytecode);

#endif // __RB_D3D_COMPILER_H__
