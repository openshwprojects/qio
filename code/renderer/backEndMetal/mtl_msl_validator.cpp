/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// mtl_msl_validator.cpp - Metal Shading Language (MSL) VFS loader, #include expander, and structural validator
#include "mtl_msl_validator.h"
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <string.h>
#include <stdio.h>

const char *MTL_GetShaderMSLFileName(rbShaderType_e shaderType) {
	switch (shaderType) {
		case RB_SHADER_GENERIC:            return "metal/genericShader.metal";
		case RB_SHADER_PER_PIXEL_LIGHTING: return "metal/perPixelLighting.metal";
		case RB_SHADER_CUBEMAP:            return "metal/cubeMapShader.metal";
		case RB_SHADER_BLENDMAP:           return "metal/blendMap.metal";
		case RB_SHADER_2D:                 return "metal/shader2D.metal";
		case RB_SHADER_DEPTH_PASS:         return "metal/depthPass.metal";
		case RB_SHADER_SHOW_NORMALS:       return "metal/showNormalColors.metal";
		default:                           return 0;
	}
}

static bool MTL_ReadVFSTextFile(vfsAPI_s *vfs, const char *relPath, str &outText) {
	outText = "";
	if (vfs == 0 || relPath == 0) {
		return true;
	}
	char *rawData = 0;
	int len = vfs->FS_ReadFile(relPath, (void **)&rawData);
	if (len <= 0 || rawData == 0) {
		return true;
	}
	outText.append(rawData, rawData + len);
	vfs->FS_FreeFile(rawData);
	return false;
}

static void MTL_StripComments(const char *src, str &outClean) {
	outClean = "";
	if (src == 0) return;
	const size_t n = strlen(src);
	arraySTD_c<char> buf;
	buf.reserve((u32)(n + 1));
	size_t i = 0;
	while (i < n) {
		if (src[i] == '/' && (i + 1) < n && src[i + 1] == '/') {
			i += 2;
			while (i < n && src[i] != '\n') {
				i++;
			}
		} else if (src[i] == '/' && (i + 1) < n && src[i + 1] == '*') {
			i += 2;
			while ((i + 1) < n && !(src[i] == '*' && src[i + 1] == '/')) {
				i++;
			}
			if ((i + 1) < n) {
				i += 2;
			}
		} else {
			buf.push_back(src[i]);
			i++;
		}
	}
	buf.push_back(0);
	outClean = buf.getArray();
}

bool MTL_ValidateMSLSourceText(const char *combinedMSL, const char *debugName, str &outError) {
	outError = "";
	const char *label = debugName ? debugName : "<msl>";
	if (combinedMSL == 0 || combinedMSL[0] == 0) {
		outError = "Empty MSL shader source in ";
		outError.append(label);
		return true;
	}

	str clean;
	MTL_StripComments(combinedMSL, clean);
	const char *s = clean.c_str();

	// 1. Check required Metal headers, namespace, uniform buffer struct, and entrypoints
	static const char *requiredTokens[] = {
		"#include <metal_stdlib>",
		"using namespace metal;",
		"struct QioUniforms",
		"u_mvpCol0",
		"u_permFlags",
		"vertex ",
		"VSMain",
		"fragment ",
		"FSMain",
		"[[stage_in]]",
		"[[buffer(1)]]",
		"[[position]]"
	};
	const u32 numReq = (u32)(sizeof(requiredTokens) / sizeof(requiredTokens[0]));
	for (u32 i = 0; i < numReq; i++) {
		if (strstr(s, requiredTokens[i]) == 0) {
			outError = "MSL validation failed in ";
			outError.append(label);
			outError.append(": missing required token '");
			outError.append(requiredTokens[i]);
			outError.append("'");
			return true;
		}
	}

	// 2. Reject HLSL-only constructs that Apple's Metal compiler forbids
	static const char *forbiddenHLSLTokens[] = {
		"SV_Position",
		"SV_Target",
		"cbuffer ",
		"register(",
		"[unroll]",
		"static const ",
		"Texture2D",
		"TextureCube",
		"SamplerState"
	};
	const u32 numForbidden = (u32)(sizeof(forbiddenHLSLTokens) / sizeof(forbiddenHLSLTokens[0]));
	for (u32 i = 0; i < numForbidden; i++) {
		if (strstr(s, forbiddenHLSLTokens[i]) != 0) {
			outError = "MSL validation failed in ";
			outError.append(label);
			outError.append(": illegal HLSL token '");
			outError.append(forbiddenHLSLTokens[i]);
			outError.append("'");
			return true;
		}
	}

	// 3. Verify balanced braces, parentheses, and attribute brackets
	int braceDepth = 0;
	int parenDepth = 0;
	int bracketDepth = 0;
	for (const char *p = s; *p; ++p) {
		if (*p == '{') braceDepth++;
		else if (*p == '}') {
			braceDepth--;
			if (braceDepth < 0) {
				outError = "MSL validation failed: unmatched '}' in ";
				outError.append(label);
				return true;
			}
		} else if (*p == '(') parenDepth++;
		else if (*p == ')') {
			parenDepth--;
			if (parenDepth < 0) {
				outError = "MSL validation failed: unmatched ')' in ";
				outError.append(label);
				return true;
			}
		} else if (*p == '[') bracketDepth++;
		else if (*p == ']') {
			bracketDepth--;
			if (bracketDepth < 0) {
				outError = "MSL validation failed: unmatched ']' in ";
				outError.append(label);
				return true;
			}
		}
	}
	if (braceDepth != 0 || parenDepth != 0 || bracketDepth != 0) {
		char buf[256];
		sprintf(buf, "MSL validation failed in %s: unbalanced delimiters (braces=%d, parens=%d, brackets=%d)",
			label, braceDepth, parenDepth, bracketDepth);
		outError = buf;
		return true;
	}

	return false;
}

bool MTL_LoadAndValidateMSLShader(
	vfsAPI_s *vfs,
	coreAPI_s *core,
	rbShaderType_e shaderType,
	str &outCombinedMSL,
	str &outError)
{
	outCombinedMSL = "";
	outError = "";
	const char *shaderPath = MTL_GetShaderMSLFileName(shaderType);
	if (shaderPath == 0) {
		outError = "Unknown rbShaderType_e";
		return true;
	}

	str commonSrc;
	if (MTL_ReadVFSTextFile(vfs, "metal/qioCommon.metal", commonSrc)) {
		outError = "Failed to load metal/qioCommon.metal from VFS";
		if (core) core->RedWarning("MTL_LoadAndValidateMSLShader: %s\n", outError.c_str());
		return true;
	}

	str stageSrc;
	if (MTL_ReadVFSTextFile(vfs, shaderPath, stageSrc)) {
		outError = "Failed to load ";
		outError.append(shaderPath);
		outError.append(" from VFS");
		if (core) core->RedWarning("MTL_LoadAndValidateMSLShader: %s\n", outError.c_str());
		return true;
	}

	// Expand #include "qioCommon.metal" inline so the combined unit compiles directly with newLibraryWithSource:
	const char *incDirective = "#include \"qioCommon.metal\"";
	const char *pos = strstr(stageSrc.c_str(), incDirective);
	if (pos) {
		const size_t prefixLen = (size_t)(pos - stageSrc.c_str());
		if (prefixLen > 0) {
			str prefix;
			prefix.setFromTo(stageSrc.c_str(), pos);
			outCombinedMSL.append(prefix.c_str());
		}
		outCombinedMSL.append(commonSrc.c_str());
		outCombinedMSL.append("\n");
		outCombinedMSL.append(pos + strlen(incDirective));
	} else {
		outCombinedMSL.append(commonSrc.c_str());
		outCombinedMSL.append("\n");
		outCombinedMSL.append(stageSrc.c_str());
	}

	if (MTL_ValidateMSLSourceText(outCombinedMSL.c_str(), shaderPath, outError)) {
		if (core) core->RedWarning("MTL_LoadAndValidateMSLShader: %s\n", outError.c_str());
		return true;
	}
	return false;
}
