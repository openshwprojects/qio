/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// mtl_msl_validator.h - Metal Shading Language (MSL) VFS loader, #include expander, and structural validator
#ifndef __MTL_MSL_VALIDATOR_H__
#define __MTL_MSL_VALIDATOR_H__

#include "../backEndShared/rbUniformData.h"
#include <shared/str.h>

struct vfsAPI_s;
struct coreAPI_s;

const char *MTL_GetShaderMSLFileName(rbShaderType_e shaderType);

bool MTL_ValidateMSLSourceText(const char *combinedMSL, const char *debugName, str &outError);

bool MTL_LoadAndValidateMSLShader(
	vfsAPI_s *vfs,
	coreAPI_s *core,
	rbShaderType_e shaderType,
	str &outCombinedMSL,
	str &outError);

#endif // __MTL_MSL_VALIDATOR_H__
